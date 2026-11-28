#include "list_updater.h"

#include "privacy/list_subscriptions.h"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

namespace dmu {

ListUpdater::ListUpdater(QObject *parent) : QObject(parent) {}

bool ListUpdater::allowed(const QUrl &url) const
{
    if (privacy::SubscriptionStore::isAllowedUrl(url)) return true;
    return allowLoopbackHttp_ && url.scheme() == QLatin1String("http")
        && (url.host() == QLatin1String("127.0.0.1") || url.host() == QLatin1String("localhost"));
}

void ListUpdater::fetch(const QString &id, const QUrl &url)
{
    if (!allowed(url)) {
        // answered asynchronously like every other result, so callers have one code path
        QTimer::singleShot(0, this, [this, id] { emit finished(id, false, {}, QStringLiteral("Адреса не дозволена (потрібен публічний https)")); });
        return;
    }
    queue_.enqueue({id, url});
    if (!reply_) startNext();
}

void ListUpdater::startNext()
{
    if (reply_ || queue_.isEmpty()) return;
    const auto [id, url] = queue_.dequeue();
    currentId_ = id;
    buffer_.clear();
    aborted_ = false;
    abortReason_.clear();
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setMaximumRedirectsAllowed(3);
    request.setTransferTimeout(TimeoutMs);
    request.setRawHeader("User-Agent", "DMU-Browser list updater");
    request.setRawHeader("Accept", "text/plain, */*;q=0.1");
    reply_ = network_.get(request);
    connect(reply_, &QNetworkReply::redirected, this, [this](const QUrl &target) {
        if (!allowed(target) && reply_) {
            aborted_ = true;
            abortReason_ = QStringLiteral("Перенаправлення на недозволену адресу");
            reply_->abort();
        }
    });
    connect(reply_, &QNetworkReply::readyRead, this, [this] {
        if (!reply_) return;
        buffer_.append(reply_->readAll());
        if (buffer_.size() > maxBytes_ && !aborted_) {
            aborted_ = true;
            abortReason_ = QStringLiteral("Список завеликий (понад %1 МБ)").arg(maxBytes_ / (1024 * 1024));
            reply_->abort();
        }
    });
    connect(reply_, &QNetworkReply::finished, this, [this] {
        QNetworkReply *reply = reply_;
        if (!reply) return;
        if (aborted_) { finish(false, abortReason_); return; }
        buffer_.append(reply->readAll());
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError) {
            finish(false, status ? QStringLiteral("Помилка сервера: HTTP %1").arg(status) : QStringLiteral("Немає зв’язку: %1").arg(reply->errorString()));
        } else if (status != 200) {
            finish(false, QStringLiteral("Несподівана відповідь: HTTP %1").arg(status));
        } else if (buffer_.isEmpty()) {
            finish(false, QStringLiteral("Порожня відповідь"));
        } else if (buffer_.size() > maxBytes_) {
            finish(false, QStringLiteral("Список завеликий"));
        } else {
            finish(true, QStringLiteral("ok"));
        }
    });
}

void ListUpdater::finish(bool ok, const QString &message)
{
    QNetworkReply *reply = reply_;
    reply_ = nullptr;
    const QString id = currentId_;
    const QByteArray data = ok ? buffer_ : QByteArray();
    buffer_.clear();
    if (reply) reply->deleteLater();
    emit finished(id, ok, data, message);
    QTimer::singleShot(0, this, &ListUpdater::startNext);
}

} // namespace dmu
