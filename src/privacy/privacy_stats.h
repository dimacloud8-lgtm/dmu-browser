#pragma once

#include <QDate>
#include <QJsonDocument>
#include <QList>
#include <QSet>
#include <QString>
#include <map>
#include <optional>
#include <utility>

namespace dmu::privacy {

enum class BlockKind { Ad, Tracker, Policy };

// Splits blocked hosts into advertising and tracking/analytics.
BlockKind classifyHost(const QString &rawHost);

struct Counts {
    int ads{0};
    int trackers{0};
    int policy{0};
    int cookies{0};
    int fingerprint{0};
    int pages{0};
    int insecurePages{0};

    int blocked() const { return ads + trackers + policy; }
    void add(const Counts &other);
};

struct SiteSummary {
    QString site;
    Counts counts;
    QList<QString> thirdParties;
};

// Daily totals and per-site detail. Not thread-safe: PrivacyStatsStore serialises access.
// Bounded: 400 days of totals, 62 days of per-site detail, 60 sites/day, 40 third parties/site.
class PrivacyStats
{
public:
    static constexpr int RetainDays = 400;
    static constexpr int DetailDays = 62;
    static constexpr int MaxSitesPerDay = 60;
    static constexpr int MaxThirdParties = 40;

    void recordBlocked(const QString &day, const QString &site, BlockKind kind);
    void recordThirdParty(const QString &day, const QString &site, const QString &host);
    void recordCookie(const QString &day, const QString &site, const QString &host);
    void recordFingerprint(const QString &day, const QString &site);
    void recordPage(const QString &day, const QString &site, bool secure);

    Counts totals(const QString &day) const;
    // `prefix` is a day ("2026-11-18") or a month ("2026-11").
    Counts totalsFor(const QString &prefix) const;
    // Last `count` days ending at `endDay` (oldest first), including empty days.
    QList<std::pair<QString, Counts>> lastDays(const QString &endDay, int count) const;
    QList<SiteSummary> topSites(const QString &prefix, int limit) const;
    std::optional<SiteSummary> siteSummary(const QString &site, const QString &sinceDay) const;

    void clear() { days_.clear(); }
    void prune(const QString &today);

    QJsonDocument toJson() const;
    static PrivacyStats fromJson(const QJsonDocument &document);
    static QString dayOf(qint64 millis);

private:
    struct SiteDay {
        Counts counts;
        QList<QString> thirdParties;
    };
    struct DayData {
        Counts totals;
        std::map<QString, SiteDay> sites;
        QList<QString> siteOrder; // first-seen order, for stable output
    };

    DayData &day(const QString &key) { return days_[key]; }
    SiteDay *site(const QString &dayKey, const QString &site);
    template <typename F> void bump(const QString &dayKey, const QString &siteName, F update);

    std::map<QString, DayData> days_;
};

} // namespace dmu::privacy
