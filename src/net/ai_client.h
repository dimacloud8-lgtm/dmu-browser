#pragma once

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>

class QNetworkReply;

namespace dmu::ai {

// Потоковий клієнт API повідомлень Anthropic (QNetworkAccessManager). Хост фіксований, перенаправлення
// вимкнені (ключ не може потрапити на інший сервер), cookie й кеш не використовуються.
class Client final : public QObject {
    Q_OBJECT
public:
    explicit Client(QObject *parent = nullptr);
    ~Client() override;

    static QUrl endpoint();
    // Лише для тестів: дозволяє loopback-адресу (http://127.0.0.1:порт/...). Інші хости відхиляються.
    bool setEndpointForTests(const QUrl &url);
    bool isBusy() const { return !reply_.isNull(); }

    // Запускає запит; новий виклик скасовує попередній.
    void stream(const QString &apiKey, const QByteArray &body);
    // Скасовує поточний запит: сигнали більше не надходять.
    void cancel();

signals:
    void text(const QString &chunk);
    // truncated — відповідь обрізано через ліміт токенів.
    void finished(bool ok, const QString &message, bool truncated);

private:
    void onReadyRead();
    void onFinished();
    // false — потік перервано помилкою (finished уже надіслано).
    bool consumeLines(bool flush);
    void fail(const QString &message);

    QNetworkAccessManager network_;
    QUrl endpoint_;
    QPointer<QNetworkReply> reply_;
    quint64 generation_{0};
    QByteArray buffer_;
    QByteArray errorBody_;
    bool truncated_{false};
    bool done_{false};
};

} // namespace dmu::ai
