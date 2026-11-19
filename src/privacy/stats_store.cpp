#include "stats_store.h"

#include "core/json_io.h"

#include <QDateTime>
#include <QTimer>

namespace dmu::privacy {

namespace {
constexpr int FlushIntervalMs = 5000;
constexpr int MaxSeenKeys = 20000;
} // namespace

PrivacyStatsStore::PrivacyStatsStore(QString path, QObject *parent) : QObject(parent), path_(std::move(path))
{
    if (!path_.isEmpty()) {
        if (const auto document = readJsonFile(path_)) stats_ = PrivacyStats::fromJson(*document);
    }
    timer_ = new QTimer(this);
    timer_->setInterval(FlushIntervalMs);
    connect(timer_, &QTimer::timeout, this, [this] {
        if (dirty_.exchange(false)) {
            flush();
            emit changed();
        }
    });
    timer_->start();
}

PrivacyStatsStore::~PrivacyStatsStore()
{
    flush();
}

QString PrivacyStatsStore::today() const
{
    return fixedDay_.isEmpty() ? PrivacyStats::dayOf(QDateTime::currentMSecsSinceEpoch()) : fixedDay_;
}

void PrivacyStatsStore::markDirty()
{
    dirty_.store(true);
}

void PrivacyStatsStore::recordBlocked(const QString &site, BlockKind kind)
{
    {
        QMutexLocker guard(&mutex_);
        stats_.recordBlocked(today(), site, kind);
    }
    markDirty();
}

void PrivacyStatsStore::noteThirdParty(const QString &site, const QString &host)
{
    {
        QMutexLocker guard(&mutex_);
        const QString day = today();
        if (seenDay_ != day || seen_.size() > MaxSeenKeys) {
            seen_.clear();
            seenDay_ = day;
        }
        const QString key = QStringLiteral("t|") + site + QLatin1Char('|') + host;
        if (seen_.contains(key)) return;
        seen_.insert(key);
        stats_.recordThirdParty(day, site, host);
    }
    markDirty();
}

void PrivacyStatsStore::noteCookie(const QString &site, const QString &host)
{
    {
        QMutexLocker guard(&mutex_);
        const QString day = today();
        if (seenDay_ != day || seen_.size() > MaxSeenKeys) {
            seen_.clear();
            seenDay_ = day;
        }
        const QString key = QStringLiteral("c|") + site + QLatin1Char('|') + host;
        if (seen_.contains(key)) return;
        seen_.insert(key);
        stats_.recordCookie(day, site, host);
    }
    markDirty();
}

void PrivacyStatsStore::recordFingerprint(const QString &site)
{
    {
        QMutexLocker guard(&mutex_);
        stats_.recordFingerprint(today(), site);
    }
    markDirty();
}

void PrivacyStatsStore::recordPage(const QString &site, bool secure)
{
    {
        QMutexLocker guard(&mutex_);
        stats_.recordPage(today(), site, secure);
    }
    markDirty();
}

void PrivacyStatsStore::clear()
{
    {
        QMutexLocker guard(&mutex_);
        stats_.clear();
        seen_.clear();
    }
    flush();
    emit changed();
}

void PrivacyStatsStore::flush()
{
    if (path_.isEmpty()) return;
    QJsonDocument document;
    {
        QMutexLocker guard(&mutex_);
        stats_.prune(today());
        document = stats_.toJson();
    }
    writeJsonAtomic(path_, document);
}

} // namespace dmu::privacy
