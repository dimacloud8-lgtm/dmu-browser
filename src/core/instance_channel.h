#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>

class QLocalServer;

namespace dmu {

// Single-instance channel: the first DMU process of a profile listens, later
// launches hand their URLs over and exit. Only http(s) URLs are accepted.
class InstanceChannel final : public QObject
{
    Q_OBJECT

public:
    explicit InstanceChannel(QObject *parent = nullptr);
    ~InstanceChannel() override;

    // Starts listening for `profile`. Returns false when that fails.
    bool listen(const QString &profile);

    // Sends `urls` (may be empty: just activate) to a running instance.
    static bool forward(const QString &profile, const QList<QUrl> &urls,
                        int timeoutMs = 1500);

    static QString serverName(const QString &profile);
    static QByteArray encode(const QList<QUrl> &urls);
    // Returns only valid http(s) URLs, at most MaximumUrls.
    static QList<QUrl> decode(const QByteArray &message);

    static constexpr int MaximumUrls = 20;
    static constexpr qint64 MaximumMessageBytes = 64 * 1024;

signals:
    void urlsReceived(const QList<QUrl> &urls);

private:
    void acceptConnection();

    QLocalServer *server_{};
};

} // namespace dmu
