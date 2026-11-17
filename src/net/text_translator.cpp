#include "text_translator.h"

#include "core/translate.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace dmu {

namespace {
constexpr int RequestTimeoutMs = 20000;
}

TextTranslator::TextTranslator(QNetworkAccessManager *network, QObject *parent,
                               const QUrl &endpointOverride)
    : QObject(parent), network_(network), endpoint_(endpointOverride)
{
}

void TextTranslator::start(const QStringList &texts, const QString &targetLanguage)
{
    abort();
    if (endpoint_.isEmpty() || endpoint_.host().toLower() == QLatin1String("translate.googleapis.com")) {
        endpoint_ = translate::endpointUrl(targetLanguage);
    }
    texts_ = texts;
    result_ = QStringList(texts.size());
    sourceLanguage_.clear();
    requests_ = 0;
    done_ = false;
    queue_ = translate::makeBatches(texts);
    if (queue_.isEmpty()) {
        done_ = true;
        emit finished(result_, QString());
        return;
    }
    pump();
}

void TextTranslator::abort()
{
    done_ = true;
    queue_.clear();
    const auto replies = active_;
    active_.clear();
    for (QNetworkReply *reply : replies) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void TextTranslator::pump()
{
    while (!done_ && active_.size() < MaximumParallelRequests && !queue_.isEmpty()) {
        if (++requests_ > MaximumRequests) {
            fail(QStringLiteral("надто великий текст сторінки"));
            return;
        }
        startRequest(queue_.takeFirst());
    }
    if (!done_ && active_.isEmpty() && queue_.isEmpty()) {
        done_ = true;
        emit finished(result_, sourceLanguage_);
    }
}

void TextTranslator::startRequest(const QList<int> &indexes)
{
    QStringList batch;
    for (const int index : indexes) batch << texts_.at(index);

    QNetworkRequest request(endpoint_);
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/x-www-form-urlencoded;charset=utf-8"));
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0"));
    request.setTransferTimeout(RequestTimeoutMs);
    // No cookies, no cache: nothing about the user is stored or sent besides the text.
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);

    QNetworkReply *reply = network_->post(request, translate::requestBody(batch));
    active_.append(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, indexes] { onReply(reply, indexes); });
}

void TextTranslator::onReply(QNetworkReply *reply, const QList<int> &indexes)
{
    active_.removeAll(reply);
    reply->deleteLater();
    if (done_) return;

    if (reply->error() != QNetworkReply::NoError) {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 429) {
            fail(QStringLiteral("Google тимчасово обмежив кількість запитів (HTTP 429); спробуйте пізніше"));
        } else {
            fail(QStringLiteral("немає зв'язку з сервісом перекладу: %1").arg(reply->errorString()));
        }
        return;
    }

    QString detected;
    const auto lines = translate::splitTranslation(reply->readAll(), indexes.size(), &detected);
    if (lines) {
        for (int i = 0; i < indexes.size(); ++i) result_[indexes.at(i)] = lines->at(i);
        if (sourceLanguage_.isEmpty()) sourceLanguage_ = detected;
    } else if (indexes.size() > 1) {  // lines got merged or split: halve the batch
        const qsizetype half = indexes.size() / 2;
        queue_.prepend(indexes.mid(half));
        queue_.prepend(indexes.mid(0, half));
    }  // a single text that cannot be matched stays untranslated
    pump();
}

void TextTranslator::fail(const QString &reason)
{
    if (done_) return;
    abort();
    emit failed(reason);
}

} // namespace dmu
