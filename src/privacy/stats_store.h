#pragma once

#include "privacy/privacy_stats.h"

#include <QMutex>
#include <QObject>
#include <QSet>
#include <QString>
#include <atomic>
#include <functional>

class QTimer;

namespace dmu::privacy {

// Thread-safe owner of PrivacyStats. Record* may be called from Chromium's IO thread; the
// state is written to disk from the owning thread at most every few seconds.
class PrivacyStatsStore final : public QObject
{
    Q_OBJECT

public:
    // An empty path keeps everything in memory.
    explicit PrivacyStatsStore(QString path, QObject *parent = nullptr);
    ~PrivacyStatsStore() override;

    void recordBlocked(const QString &site, BlockKind kind);
    // Distinct third-party hosts and cookie-carrying hosts are counted once per site and day.
    void noteThirdParty(const QString &site, const QString &host);
    void noteCookie(const QString &site, const QString &host);
    void recordFingerprint(const QString &site);
    void recordPage(const QString &site, bool secure);

    template <typename F> auto read(F &&reader) const
    {
        QMutexLocker guard(&mutex_);
        return reader(stats_, today());
    }

    void clear();
    void flush();

    // Test hook: day used instead of the real clock when non-empty.
    void setFixedDay(const QString &day) { fixedDay_ = day; }

signals:
    void changed(); // emitted on the owner thread, throttled

private:
    QString today() const;
    void markDirty();

    mutable QMutex mutex_;
    PrivacyStats stats_;
    QSet<QString> seen_;
    QString seenDay_;
    QString path_;
    QString fixedDay_;
    std::atomic<bool> dirty_{false};
    QTimer *timer_{};
};

} // namespace dmu::privacy
