#pragma once

#include <QByteArray>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPair>
#include <QQueue>
#include <QUrl>

class QNetworkReply;

namespace dmu {

// Downloads filter lists one at a time: https only, public hosts only, a size limit, a timeout, and redirects that
// never leave https. The caller decides what to do with the bytes.
class ListUpdater final : public QObject
{
    Q_OBJECT

public:
    static constexpr qint64 DefaultMaxBytes = 25 * 1024 * 1024;
    static constexpr int TimeoutMs = 30000;

    explicit ListUpdater(QObject *parent = nullptr);

    void setMaxBytes(qint64 bytes) { maxBytes_ = bytes; }
    void setAllowLoopbackHttp(bool allow) { allowLoopbackHttp_ = allow; }  // tests only
    bool isBusy() const { return reply_ != nullptr || !queue_.isEmpty(); }

    // Queues a download; `finished` is always emitted once for it (also for an address that is refused).
    void fetch(const QString &id, const QUrl &url);

signals:
    void finished(const QString &id, bool ok, const QByteArray &data, const QString &message);

private:
    void startNext();
    void finish(bool ok, const QString &message);
    bool allowed(const QUrl &url) const;

    QNetworkAccessManager network_;
    QQueue<QPair<QString, QUrl>> queue_;
    QNetworkReply *reply_{nullptr};
    QString currentId_;
    QByteArray buffer_;
    qint64 maxBytes_{DefaultMaxBytes};
    bool allowLoopbackHttp_{false};
    bool aborted_{false};
    QString abortReason_;
};

} // namespace dmu
