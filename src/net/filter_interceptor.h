#pragma once

#include <QReadWriteLock>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QWebEngineUrlRequestInterceptor>
#include <atomic>

namespace dmu::privacy { class PrivacyStatsStore; }

namespace dmu {

struct InterceptorOptions {
    bool upgradeHttps{true};
    bool sendGpc{true};
    bool blockTrackers{true};
};

// Runs on the Chromium IO thread: blocks listed hosts, upgrades HTTP to
// HTTPS and adds privacy headers. All state is guarded or atomic.
class FilterInterceptor final : public QWebEngineUrlRequestInterceptor
{
    Q_OBJECT

public:
    enum class ImportMode { Merge, Replace };

    FilterInterceptor(QString listPath, QSet<QString> policyHosts,
                      QObject *parent = nullptr);

    void interceptRequest(QWebEngineUrlRequestInfo &info) override;

    void setOptions(const InterceptorOptions &options,
                    const QStringList &httpsExceptions);
    bool importList(const QString &sourcePath, ImportMode mode,
                    QString *errorMessage = nullptr);

    // Optional: counts blocked requests and third-party hosts per visited site (null in private windows).
    void setStatsStore(privacy::PrivacyStatsStore *store) { stats_.store(store); }

    int blockedHostCount() const;
    qint64 blockedRequestCount() const { return blockedRequests_.load(); }

    static bool isValidHostname(const QString &hostname);
    static QStringList parseHostLine(const QString &line);
    static QSet<QString> defaultHosts();

private:
    bool persist(const QSet<QString> &hosts, QString *errorMessage) const;

    mutable QReadWriteLock lock_;
    QSet<QString> builtinHosts_;
    QSet<QString> importedHosts_;
    QSet<QString> policyHosts_;
    QSet<QString> httpsExceptions_;
    QString listPath_;

    std::atomic<bool> upgradeHttps_{true};
    std::atomic<bool> sendGpc_{true};
    std::atomic<bool> blockTrackers_{true};
    std::atomic<qint64> blockedRequests_{0};
    std::atomic<privacy::PrivacyStatsStore *> stats_{nullptr};
};

} // namespace dmu
