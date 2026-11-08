#include "instance_channel.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPointer>
#include <QTimer>

namespace dmu {

QString InstanceChannel::serverName(const QString &profile)
{
    return QStringLiteral("dmu-browser-") + profile;
}

QByteArray InstanceChannel::encode(const QList<QUrl> &urls)
{
    QJsonArray array;
    for (const QUrl &url : urls) array.append(url.toString(QUrl::FullyEncoded));
    return QJsonDocument(QJsonObject{{"urls", array}}).toJson(QJsonDocument::Compact);
}

QList<QUrl> InstanceChannel::decode(const QByteArray &message)
{
    QList<QUrl> result;
    if (message.size() > MaximumMessageBytes) return result;
    const QJsonDocument document = QJsonDocument::fromJson(message);
    if (!document.isObject()) return result;

    for (const QJsonValue &value : document.object().value("urls").toArray()) {
        if (result.size() >= MaximumUrls) break;
        const QUrl url(value.toString(), QUrl::StrictMode);
        const QString scheme = url.scheme().toLower();
        if (url.isValid() && !url.host().isEmpty()
            && (scheme == QLatin1String("http") || scheme == QLatin1String("https"))) {
            result.append(url);
        }
    }
    return result;
}

InstanceChannel::InstanceChannel(QObject *parent) : QObject(parent) {}

InstanceChannel::~InstanceChannel() = default;

bool InstanceChannel::listen(const QString &profile)
{
    if (server_) return true;
    server_ = new QLocalServer(this);
    server_->setSocketOptions(QLocalServer::UserAccessOption);
    const QString name = serverName(profile);
    QLocalServer::removeServer(name);  // stale socket of a crashed instance
    if (!server_->listen(name)) {
        delete server_;
        server_ = nullptr;
        return false;
    }
    connect(server_, &QLocalServer::newConnection, this, &InstanceChannel::acceptConnection);
    return true;
}

void InstanceChannel::acceptConnection()
{
    while (QLocalSocket *socket = server_->nextPendingConnection()) {
        QPointer<QLocalSocket> guard(socket);
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        // A silent peer must not keep the socket alive.
        QTimer::singleShot(3000, socket, [guard] { if (guard) guard->abort(); });

        connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
            if (socket->bytesAvailable() > MaximumMessageBytes) {
                socket->abort();
                return;
            }
            if (!socket->property("dmuDone").toBool() && socket->canReadLine()) {
                socket->setProperty("dmuDone", true);
                emit urlsReceived(decode(socket->readLine()));
                socket->write("ok\n");
                socket->disconnectFromServer();
            }
        });
    }
}

bool InstanceChannel::forward(const QString &profile, const QList<QUrl> &urls, int timeoutMs)
{
    QLocalSocket socket;
    socket.connectToServer(serverName(profile));
    if (!socket.waitForConnected(timeoutMs)) return false;

    socket.write(encode(urls) + '\n');
    if (!socket.waitForBytesWritten(timeoutMs)) return false;
    // Wait for the acknowledgement so the receiver has really taken the URLs.
    return socket.waitForReadyRead(timeoutMs) && socket.readAll().startsWith("ok");
}

} // namespace dmu
