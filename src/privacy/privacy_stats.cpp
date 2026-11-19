#include "privacy_stats.h"

#include "core/url_utils.h"
#include "privacy/site_utils.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

namespace dmu::privacy {

namespace {
int clampCount(const QJsonValue &value)
{
    return static_cast<int>(std::clamp(value.toDouble(0), 0.0, 1'000'000'000.0));
}

QJsonArray countsToJson(const Counts &c)
{
    return {c.ads, c.trackers, c.policy, c.cookies, c.fingerprint, c.pages, c.insecurePages};
}

Counts countsFromJson(const QJsonValue &value)
{
    const QJsonArray a = value.toArray();
    return {clampCount(a.at(0)), clampCount(a.at(1)), clampCount(a.at(2)), clampCount(a.at(3)),
            clampCount(a.at(4)), clampCount(a.at(5)), clampCount(a.at(6))};
}

bool validDay(const QString &key)
{
    static const QRegularExpression pattern(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}$"));
    return pattern.match(key).hasMatch();
}
} // namespace

BlockKind classifyHost(const QString &rawHost)
{
    static const QSet<QString> adHosts{
        "doubleclick.net", "googlesyndication.com", "googleadservices.com", "googletagservices.com",
        "adservice.google.com", "2mdn.net", "adnxs.com", "adsrvr.org", "rubiconproject.com", "pubmatic.com",
        "openx.net", "casalemedia.com", "smartadserver.com", "moatads.com", "adform.net", "criteo.com",
        "taboola.com", "outbrain.com", "amazon-adsystem.com", "advertising.com", "serving-sys.com",
        "ads.linkedin.com", "ads-twitter.com", "ads.yahoo.com", "an.yandex.ru", "adsymptotic.com", "tapad.com",
        "everesttech.net", "bluekai.com"};
    return url::hostInSet(url::normalizeHost(rawHost), adHosts) ? BlockKind::Ad : BlockKind::Tracker;
}

void Counts::add(const Counts &o)
{
    ads += o.ads;
    trackers += o.trackers;
    policy += o.policy;
    cookies += o.cookies;
    fingerprint += o.fingerprint;
    pages += o.pages;
    insecurePages += o.insecurePages;
}

PrivacyStats::SiteDay *PrivacyStats::site(const QString &dayKey, const QString &siteName)
{
    DayData &d = day(dayKey);
    if (const auto it = d.sites.find(siteName); it != d.sites.end()) return &it->second;
    if (siteName.isEmpty() || static_cast<int>(d.sites.size()) >= MaxSitesPerDay) return nullptr;
    d.siteOrder.append(siteName);
    return &d.sites[siteName];
}

template <typename F> void PrivacyStats::bump(const QString &dayKey, const QString &siteName, F update)
{
    update(day(dayKey).totals);
    if (SiteDay *s = site(dayKey, siteName)) update(s->counts);
}

void PrivacyStats::recordBlocked(const QString &day, const QString &site, BlockKind kind)
{
    bump(day, site, [kind](Counts &c) {
        switch (kind) {
        case BlockKind::Ad: ++c.ads; break;
        case BlockKind::Tracker: ++c.trackers; break;
        case BlockKind::Policy: ++c.policy; break;
        }
    });
}

void PrivacyStats::recordThirdParty(const QString &dayKey, const QString &siteName, const QString &host)
{
    SiteDay *s = site(dayKey, siteName);
    if (!s || s->thirdParties.size() >= MaxThirdParties) return;
    const QString party = siteOf(host);
    if (!party.isEmpty() && !s->thirdParties.contains(party)) s->thirdParties.append(party);
}

void PrivacyStats::recordCookie(const QString &day, const QString &site, const QString &host)
{
    bump(day, site, [](Counts &c) { ++c.cookies; });
    recordThirdParty(day, site, host);
}

void PrivacyStats::recordFingerprint(const QString &day, const QString &site)
{
    bump(day, site, [](Counts &c) { ++c.fingerprint; });
}

void PrivacyStats::recordPage(const QString &day, const QString &site, bool secure)
{
    bump(day, site, [secure](Counts &c) {
        ++c.pages;
        if (!secure) ++c.insecurePages;
    });
}

Counts PrivacyStats::totals(const QString &day) const
{
    const auto it = days_.find(day);
    return it == days_.end() ? Counts{} : it->second.totals;
}

Counts PrivacyStats::totalsFor(const QString &prefix) const
{
    Counts sum;
    for (auto it = days_.lower_bound(prefix); it != days_.end() && it->first.startsWith(prefix); ++it) sum.add(it->second.totals);
    return sum;
}

QList<std::pair<QString, Counts>> PrivacyStats::lastDays(const QString &endDay, int count) const
{
    QList<std::pair<QString, Counts>> result;
    const QDate end = QDate::fromString(endDay, Qt::ISODate);
    for (int back = count - 1; back >= 0; --back) {
        const QString key = end.addDays(-back).toString(Qt::ISODate);
        result.append({key, totals(key)});
    }
    return result;
}

QList<SiteSummary> PrivacyStats::topSites(const QString &prefix, int limit) const
{
    QList<SiteSummary> merged;
    QHash<QString, int> index;
    for (auto it = days_.lower_bound(prefix); it != days_.end() && it->first.startsWith(prefix); ++it) {
        for (const QString &name : it->second.siteOrder) {
            const SiteDay &s = it->second.sites.at(name);
            int i = index.value(name, -1);
            if (i < 0) {
                i = static_cast<int>(merged.size());
                index.insert(name, i);
                merged.append({name, {}, {}});
            }
            merged[i].counts.add(s.counts);
            for (const QString &p : s.thirdParties) {
                if (!merged[i].thirdParties.contains(p)) merged[i].thirdParties.append(p);
            }
        }
    }
    std::stable_sort(merged.begin(), merged.end(), [](const SiteSummary &a, const SiteSummary &b) {
        const int wa = a.counts.blocked() + a.counts.cookies;
        const int wb = b.counts.blocked() + b.counts.cookies;
        return wa != wb ? wa > wb : a.site < b.site;
    });
    if (merged.size() > limit) merged.resize(limit);
    return merged;
}

std::optional<SiteSummary> PrivacyStats::siteSummary(const QString &siteName, const QString &sinceDay) const
{
    SiteSummary summary{siteName, {}, {}};
    bool found = false;
    for (auto it = days_.lower_bound(sinceDay); it != days_.end(); ++it) {
        const auto s = it->second.sites.find(siteName);
        if (s == it->second.sites.end()) continue;
        summary.counts.add(s->second.counts);
        for (const QString &p : s->second.thirdParties) {
            if (!summary.thirdParties.contains(p)) summary.thirdParties.append(p);
        }
        found = true;
    }
    return found ? std::optional<SiteSummary>(summary) : std::nullopt;
}

void PrivacyStats::prune(const QString &today)
{
    const QDate date = QDate::fromString(today, Qt::ISODate);
    if (!date.isValid()) return;
    const QString keepTotals = date.addDays(-RetainDays).toString(Qt::ISODate);
    const QString keepDetail = date.addDays(-DetailDays).toString(Qt::ISODate);
    days_.erase(days_.begin(), days_.lower_bound(keepTotals));
    for (auto it = days_.begin(); it != days_.end() && it->first < keepDetail; ++it) {
        it->second.sites.clear();
        it->second.siteOrder.clear();
    }
}

QString PrivacyStats::dayOf(qint64 millis)
{
    return QDateTime::fromMSecsSinceEpoch(millis).date().toString(Qt::ISODate);
}

QJsonDocument PrivacyStats::toJson() const
{
    QJsonObject daysObject;
    for (const auto &[key, data] : days_) {
        QJsonObject sites;
        for (const QString &name : data.siteOrder) {
            const SiteDay &s = data.sites.at(name);
            QJsonArray parties;
            for (const QString &p : s.thirdParties) parties.append(p);
            sites.insert(name, QJsonObject{{"c", countsToJson(s.counts)}, {"p", parties}});
        }
        daysObject.insert(key, QJsonObject{{"t", countsToJson(data.totals)}, {"s", sites}});
    }
    return QJsonDocument(QJsonObject{{"v", 1}, {"days", daysObject}});
}

PrivacyStats PrivacyStats::fromJson(const QJsonDocument &document)
{
    PrivacyStats stats;
    const QJsonObject rawDays = document.object().value("days").toObject();
    for (auto it = rawDays.begin(); it != rawDays.end(); ++it) {
        if (!validDay(it.key()) || !it.value().isObject()) continue;
        const QJsonObject o = it.value().toObject();
        DayData data;
        data.totals = countsFromJson(o.value("t"));
        const QJsonObject sites = o.value("s").toObject();
        for (auto s = sites.begin(); s != sites.end(); ++s) {
            if (static_cast<int>(data.sites.size()) >= MaxSitesPerDay) break;
            if (!s.value().isObject()) continue;
            const QJsonObject so = s.value().toObject();
            SiteDay sd;
            sd.counts = countsFromJson(so.value("c"));
            for (const QJsonValue &p : so.value("p").toArray()) {
                if (p.isString() && sd.thirdParties.size() < MaxThirdParties) sd.thirdParties.append(p.toString());
            }
            data.siteOrder.append(s.key());
            data.sites[s.key()] = sd;
        }
        stats.days_[it.key()] = data;
    }
    return stats;
}

} // namespace dmu::privacy
