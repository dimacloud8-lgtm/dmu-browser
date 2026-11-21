#include "net/ai_client.h"

#include "core/assistant.h"

#include <QNetworkReply>
#include <QNetworkRequest>

namespace dmu::ai {

namespace {
constexpr int TimeoutMs = 90 * 1000;
constexpr qsizetype MaxErrorBytes = 8 * 1024;
constexpr qsizetype MaxLineBytes = 1024 * 1024;
} // namespace

Client::Client(QObject *parent) : QObject(parent), endpoint_(endpoint()) {}

Client::~Client() { cancel(); }

QUrl Client::endpoint() { return QUrl(QStringLiteral("https://api.anthropic.com/v1/messages")); }

bool Client::setEndpointForTests(const QUrl &url)
{
    if (url.scheme() != QLatin1String("http") || url.host() != QLatin1String("127.0.0.1")) return false;
    endpoint_ = url;
    return true;
}

void Client::stream(const QString &apiKey, const QByteArray &body)
{
    cancel();
    buffer_.clear();
    errorBody_.clear();
    truncated_ = false;
    done_ = false;

    QNetworkRequest request(endpoint_);
    request.setRawHeader("x-api-key", apiKey.toUtf8());
    request.setRawHeader("anthropic-version", prompts::ApiVersion);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("accept", "text/event-stream");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setTransferTimeout(TimeoutMs);

    const quint64 id = ++generation_;
    reply_ = network_.post(request, body);
    connect(reply_, &QNetworkReply::readyRead, this, [this, id] { if (id == generation_) onReadyRead(); });
    connect(reply_, &QNetworkReply::finished, this, [this, id] { if (id == generation_) onFinished(); });
}

void Client::cancel()
{
    ++generation_;
    if (QNetworkReply *reply = reply_.data()) {
        reply_.clear();
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void Client::fail(const QString &message)
{
    done_ = true;
    QNetworkReply *reply = reply_.data();
    ++generation_;  // подальші сигнали відповіді ігноруються
    if (reply) {
        reply_.clear();
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    emit finished(false, message, false);
}

bool Client::consumeLines(bool flush)
{
    for (;;) {
        qsizetype end = buffer_.indexOf('\n');
        if (end < 0) {
            if (!flush || buffer_.isEmpty()) break;
            end = buffer_.size();
        }
        QByteArray raw = buffer_.left(end);
        buffer_.remove(0, qMin(buffer_.size(), end + 1));
        if (raw.endsWith('\r')) raw.chop(1);
        const auto event = SseParser().feed(QString::fromUtf8(raw));
        if (!event) continue;
        switch (event->kind) {
        case SseParser::Event::Kind::Text:
            emit text(event->value);
            break;
        case SseParser::Event::Kind::Stop:
            if (event->value == QLatin1String("max_tokens")) truncated_ = true;
            break;
        case SseParser::Event::Kind::Failure:
            fail(event->value);
            return false;
        }
        if (done_) return false;
    }
    if (buffer_.size() > MaxLineBytes) {
        fail(QStringLiteral("Некоректна відповідь сервера"));
        return false;
    }
    return true;
}

void Client::onReadyRead()
{
    QNetworkReply *reply = reply_.data();
    if (!reply) return;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 200) {  // тіло помилки: збираємо обмежену кількість байтів
        const QByteArray chunk = reply->readAll();
        if (errorBody_.size() < MaxErrorBytes) errorBody_.append(chunk.left(MaxErrorBytes - errorBody_.size()));
        return;
    }
    buffer_.append(reply->readAll());
    consumeLines(false);
}

void Client::onFinished()
{
    QNetworkReply *reply = reply_.data();
    if (!reply) return;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError error = reply->error();
    if (status != 200) {
        const QByteArray rest = reply->readAll();
        if (errorBody_.size() < MaxErrorBytes) errorBody_.append(rest.left(MaxErrorBytes - errorBody_.size()));
    } else {
        buffer_.append(reply->readAll());
    }
    reply_.clear();
    reply->deleteLater();
    ++generation_;

    if (status != 200) {
        const QString message = status > 0 ? errors::fromBody(errorBody_, status)
                                           : QStringLiteral("Немає з'єднання з сервером або його перервано");
        emit finished(false, message, false);
        return;
    }
    if (error != QNetworkReply::NoError) {
        emit finished(false, QStringLiteral("Немає з'єднання з сервером або його перервано"), false);
        return;
    }
    if (!consumeLines(true)) return;
    emit finished(true, QString(), truncated_);
}

} // namespace dmu::ai
