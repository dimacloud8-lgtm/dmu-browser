#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace dmu::privacy {

// Filter lists the browser keeps up to date by itself. Nothing is downloaded until the user switches a list on.
struct Subscription {
    enum class Kind { Ads, Malicious };  // Ads: hosts + element hiding rules; Malicious: hosts of phishing/malware sites

    QString id;
    QString name;
    QUrl url;
    Kind kind{Kind::Ads};
    bool enabled{false};
    bool custom{false};
    qint64 lastUpdateMs{0};  // last successful update
    qint64 lastAttemptMs{0};
    QString lastStatus;      // "ok: 1234 записів" or the reason of the failure
};

class SubscriptionStore
{
public:
    static constexpr int MaxSubscriptions = 30;
    static constexpr int DefaultIntervalHours = 24;

    SubscriptionStore();  // starts with the presets (all off)

    // Only public https addresses: no credentials, no local/private hosts, no odd ports.
    static bool isAllowedUrl(const QUrl &url);
    static QList<Subscription> presets();

    const QList<Subscription> &items() const { return items_; }
    int intervalHours() const { return intervalHours_; }
    void setIntervalHours(int hours);  // 6, 12, 24, 72 or 168

    bool setEnabled(const QString &id, bool enabled);
    // Adds the user's own list; returns the new id or an empty string (invalid address, duplicate, limit).
    QString addCustom(const QString &name, const QUrl &url, Subscription::Kind kind);
    bool remove(const QString &id);  // only custom lists can be removed

    // Enabled lists whose last attempt is older than the interval (a failed attempt is retried after one hour).
    QStringList dueIds(qint64 nowMs) const;
    void markResult(const QString &id, qint64 nowMs, bool ok, const QString &status);
    const Subscription *find(const QString &id) const;

    QByteArray toJson() const;
    bool loadJson(const QByteArray &data);

private:
    Subscription *findMutable(const QString &id);

    QList<Subscription> items_;
    int intervalHours_{DefaultIntervalHours};
};

} // namespace dmu::privacy
