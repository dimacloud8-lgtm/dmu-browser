#include "list_subscriptions.h"

#include <QCryptographicHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace dmu::privacy {

namespace {
bool isPrivateAddress(const QHostAddress &a)
{
    return a.isLoopback() || a.isMulticast() || a.isNull() || a.isInSubnet(QHostAddress::parseSubnet(QStringLiteral("10.0.0.0/8")))
        || a.isInSubnet(QHostAddress::parseSubnet(QStringLiteral("172.16.0.0/12")))
        || a.isInSubnet(QHostAddress::parseSubnet(QStringLiteral("192.168.0.0/16")))
        || a.isInSubnet(QHostAddress::parseSubnet(QStringLiteral("169.254.0.0/16")))
        || a.isInSubnet(QHostAddress::parseSubnet(QStringLiteral("100.64.0.0/10")))
        || a.isInSubnet(QHostAddress::parseSubnet(QStringLiteral("0.0.0.0/8")))
        || a.isInSubnet(QHostAddress::parseSubnet(QStringLiteral("fc00::/7")))
        || a.isInSubnet(QHostAddress::parseSubnet(QStringLiteral("fe80::/10")));
}
} // namespace

bool SubscriptionStore::isAllowedUrl(const QUrl &url)
{
    if (!url.isValid() || url.scheme().toLower() != QLatin1String("https") || !url.userInfo().isEmpty()) return false;
    if (url.toString().size() > 500) return false;
    if (url.port() != -1 && url.port() != 443) return false;
    const QString host = url.host().toLower();
    if (host.isEmpty() || host == QLatin1String("localhost") || host.endsWith(QLatin1String(".localhost"))
        || host.endsWith(QLatin1String(".local")) || host.endsWith(QLatin1String(".internal")) || host.endsWith(QLatin1String(".lan"))) {
        return false;
    }
    QHostAddress address;
    if (address.setAddress(host)) return !isPrivateAddress(address);
    return host.contains(QLatin1Char('.'));  // a public name has at least two labels
}

QList<Subscription> SubscriptionStore::presets()
{
    const auto make = [](const char *id, const QString &name, const char *url, Subscription::Kind kind) {
        Subscription s;
        s.id = QString::fromLatin1(id);
        s.name = name;
        s.url = QUrl(QString::fromLatin1(url));
        s.kind = kind;
        return s;
    };
    return {
        make("easylist", QStringLiteral("EasyList — реклама та приховування елементів"), "https://easylist.to/easylist/easylist.txt", Subscription::Kind::Ads),
        make("peterlowe", QStringLiteral("Peter Lowe — рекламні та трекерні сервери"),
             "https://pgl.yoyo.org/adservers/serverlist.php?hostformat=hosts&showintro=0&mimetype=plaintext", Subscription::Kind::Ads),
        make("urlhaus", QStringLiteral("URLhaus — шкідливі сайти"), "https://urlhaus.abuse.ch/downloads/hostfile/", Subscription::Kind::Malicious),
    };
}

SubscriptionStore::SubscriptionStore() : items_(presets()) {}

void SubscriptionStore::setIntervalHours(int hours)
{
    static const int allowed[] = {6, 12, 24, 72, 168};
    intervalHours_ = std::find(std::begin(allowed), std::end(allowed), hours) != std::end(allowed) ? hours : DefaultIntervalHours;
}

Subscription *SubscriptionStore::findMutable(const QString &id)
{
    for (Subscription &s : items_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

const Subscription *SubscriptionStore::find(const QString &id) const
{
    for (const Subscription &s : items_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

bool SubscriptionStore::setEnabled(const QString &id, bool enabled)
{
    Subscription *s = findMutable(id);
    if (!s) return false;
    s->enabled = enabled;
    if (enabled) s->lastAttemptMs = 0;  // due immediately
    return true;
}

QString SubscriptionStore::addCustom(const QString &name, const QUrl &url, Subscription::Kind kind)
{
    if (!isAllowedUrl(url) || items_.size() >= MaxSubscriptions) return {};
    const QString canonical = url.toString(QUrl::FullyEncoded);
    for (const Subscription &s : std::as_const(items_)) {
        if (s.url.toString(QUrl::FullyEncoded) == canonical) return {};
    }
    Subscription s;
    s.id = QStringLiteral("u") + QString::fromLatin1(QCryptographicHash::hash(canonical.toUtf8(), QCryptographicHash::Sha256).toHex().left(10));
    s.name = name.simplified().left(80);
    if (s.name.isEmpty()) s.name = url.host();
    s.url = url;
    s.kind = kind;
    s.custom = true;
    s.enabled = true;
    items_.append(s);
    return s.id;
}

bool SubscriptionStore::remove(const QString &id)
{
    for (int i = 0; i < items_.size(); ++i) {
        if (items_.at(i).id == id) {
            if (!items_.at(i).custom) return false;
            items_.removeAt(i);
            return true;
        }
    }
    return false;
}

QStringList SubscriptionStore::dueIds(qint64 nowMs) const
{
    QStringList due;
    const qint64 interval = qint64(intervalHours_) * 3600 * 1000, retry = 3600 * 1000;
    for (const Subscription &s : items_) {
        if (!s.enabled) continue;
        const bool lastFailed = s.lastAttemptMs > s.lastUpdateMs;
        const qint64 wait = lastFailed ? retry : interval;
        if (s.lastAttemptMs == 0 || nowMs - s.lastAttemptMs >= wait || nowMs < s.lastAttemptMs) due.append(s.id);
    }
    return due;
}

void SubscriptionStore::markResult(const QString &id, qint64 nowMs, bool ok, const QString &status)
{
    Subscription *s = findMutable(id);
    if (!s) return;
    s->lastAttemptMs = nowMs;
    if (ok) s->lastUpdateMs = nowMs;
    s->lastStatus = status.left(200);
}

QByteArray SubscriptionStore::toJson() const
{
    QJsonArray array;
    for (const Subscription &s : items_) {
        array.append(QJsonObject{{"id", s.id}, {"name", s.name}, {"url", s.url.toString(QUrl::FullyEncoded)},
                                 {"kind", s.kind == Subscription::Kind::Ads ? "ads" : "malicious"}, {"on", s.enabled},
                                 {"custom", s.custom}, {"ok", double(s.lastUpdateMs)}, {"try", double(s.lastAttemptMs)},
                                 {"status", s.lastStatus}});
    }
    return QJsonDocument(QJsonObject{{"v", 1}, {"interval", intervalHours_}, {"items", array}}).toJson(QJsonDocument::Compact);
}

bool SubscriptionStore::loadJson(const QByteArray &data)
{
    const QJsonDocument document = QJsonDocument::fromJson(data);
    if (!document.isObject() || document.object().value("v").toInt() != 1) return false;
    SubscriptionStore fresh;  // presets first, saved state is laid over them
    fresh.setIntervalHours(document.object().value("interval").toInt());
    for (const QJsonValue &value : document.object().value("items").toArray()) {
        const QJsonObject o = value.toObject();
        const QString id = o.value("id").toString();
        const QUrl url(o.value("url").toString(), QUrl::StrictMode);
        const bool custom = o.value("custom").toBool();
        Subscription *known = fresh.findMutable(id);
        if (known && !custom) {  // a preset: only its state is taken from the file, never its address
            known->enabled = o.value("on").toBool();
            known->lastUpdateMs = static_cast<qint64>(o.value("ok").toDouble());
            known->lastAttemptMs = static_cast<qint64>(o.value("try").toDouble());
            known->lastStatus = o.value("status").toString().left(200);
        } else if (custom && isAllowedUrl(url) && fresh.items_.size() < MaxSubscriptions && !known) {
            Subscription s;
            s.id = id.left(16);
            if (s.id.isEmpty()) continue;
            s.name = o.value("name").toString().simplified().left(80);
            s.url = url;
            s.kind = o.value("kind").toString() == QLatin1String("malicious") ? Subscription::Kind::Malicious : Subscription::Kind::Ads;
            s.custom = true;
            s.enabled = o.value("on").toBool();
            s.lastUpdateMs = static_cast<qint64>(o.value("ok").toDouble());
            s.lastAttemptMs = static_cast<qint64>(o.value("try").toDouble());
            s.lastStatus = o.value("status").toString().left(200);
            fresh.items_.append(s);
        }
    }
    *this = fresh;
    return true;
}

} // namespace dmu::privacy
