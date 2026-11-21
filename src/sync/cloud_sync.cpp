#include "cloud_sync.h"

#include "core/translate.h"
#include "core/url_utils.h"
#include "privacy/aes_gcm.h"

#include <QCryptographicHash>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>

namespace dmu::sync {

const char *const FileName = "dmu-sync.dmusync";

namespace {

const QByteArray Aad = QByteArrayLiteral("dmu-sync-v1");
const QString DataFormat = QStringLiteral("dmu-sync-data");

QByteArray compact(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }
QByteArray compactValue(const QJsonValue &v) { return QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact); }

qint64 num(const QJsonValue &v) { return static_cast<qint64>(v.toDouble(0)); }

template <typename T>
void sortNewestFirst(QList<T> &list)
{
    std::sort(list.begin(), list.end(), [](const T &x, const T &y) { return x.time != y.time ? x.time > y.time : x.url < y.url; });
}

QString deviceKey(const Device &d)
{
    QStringList urls;
    for (const Tab &t : d.tabs) urls << t.url;
    return d.name + QLatin1Char('|') + urls.join(QLatin1Char(','));
}

QByteArray randomBytes(int size)
{
    QByteArray bytes(size, Qt::Uninitialized);
    QRandomGenerator *generator = QRandomGenerator::system();
    for (int i = 0; i < size; ++i) bytes[i] = static_cast<char>(generator->bounded(256));
    return bytes;
}

QByteArray deriveKey(const QString &passphrase, const QByteArray &salt, int iterations)
{
    return QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha256, passphrase.toUtf8(), salt, iterations, 32);
}

QByteArray decodeB64(const QJsonValue &value, bool *ok)
{
    const QByteArray text = value.toString().toLatin1();
    const auto decoded = QByteArray::fromBase64Encoding(text, QByteArray::Base64Encoding | QByteArray::AbortOnBase64DecodingErrors);
    *ok = decoded.decodingStatus == QByteArray::Base64DecodingStatus::Ok && !text.isEmpty();
    return decoded.decoded;
}

std::optional<SettingsBlock> newerSettings(const std::optional<SettingsBlock> &a, const std::optional<SettingsBlock> &b)
{
    if (!a) return b;
    if (!b) return a;
    if (a->time != b->time) return a->time > b->time ? a : b;
    return compact(a->values) >= compact(b->values) ? a : b; // детермінований вибір за рівного часу
}

} // namespace

// ---------- розбір і серіалізація знімка ----------

QString cleanUrl(const QString &url)
{
    if (url.isEmpty() || url.size() > MaxUrl) return {};
    const QUrl parsed(url, QUrl::StrictMode);
    if (!parsed.isValid()) return {};
    const QString scheme = parsed.scheme().toLower();
    if ((scheme != QLatin1String("http") && scheme != QLatin1String("https")) || parsed.host().isEmpty()) return {};
    return url;
}

bool isValidDeviceId(const QString &id)
{
    static const QRegularExpression pattern(QStringLiteral("^[0-9a-f]{8,32}$"));
    return pattern.match(id).hasMatch();
}

bool coveredByRanges(const QList<HistoryRange> &ranges, qint64 time)
{
    for (const HistoryRange &r : ranges) {
        if (time >= r.from && time <= r.to) return true;
    }
    return false;
}

namespace {
QJsonArray rangesToJson(const QList<HistoryRange> &ranges)
{
    QJsonArray array;
    for (const HistoryRange &r : ranges) {
        array.append(QJsonObject{{"from", static_cast<double>(r.from)}, {"to", static_cast<double>(r.to)}, {"at", static_cast<double>(r.at)}});
    }
    return array;
}

// Файл із хмари недовірений: недійсні періоди пропускаються, ліміт застосовується.
QList<HistoryRange> rangesFromJson(const QJsonValue &value)
{
    QList<HistoryRange> ranges;
    for (const QJsonValue &v : value.toArray()) {
        if (!v.isObject()) continue;
        const QJsonObject o = v.toObject();
        const qint64 from = num(o.value("from")), to = num(o.value("to"));
        if (from < 0 || to < from) continue;
        ranges.append({from, to, num(o.value("at"))});
        if (ranges.size() >= MaxHistoryRanges) break;
    }
    return ranges;
}
} // namespace

QByteArray Snapshot::toJson() const
{
    QJsonArray bookmarkArray;
    for (const Bookmark &b : bookmarks) {
        QJsonObject o{{"url", b.url}, {"title", b.title}, {"time", static_cast<double>(b.time)}};
        if (b.deleted) o.insert("del", true);
        bookmarkArray.append(o);
    }
    QJsonArray historyArray;
    for (const HistoryItem &h : history) {
        historyArray.append(QJsonObject{{"url", h.url}, {"title", h.title}, {"time", static_cast<double>(h.time)}});
    }
    QJsonObject deviceObject;
    for (auto it = devices.cbegin(); it != devices.cend(); ++it) {
        QJsonArray tabs;
        for (const Tab &t : it->tabs) tabs.append(QJsonObject{{"url", t.url}, {"title", t.title}});
        deviceObject.insert(it.key(), QJsonObject{{"name", it->name}, {"time", static_cast<double>(it->time)}, {"tabs", tabs}});
    }
    QJsonObject root{{"format", DataFormat}, {"v", 1}, {"bookmarks", bookmarkArray}, {"history", historyArray},
                     {"devices", deviceObject}};
    if (settings) root.insert("settings", QJsonObject{{"time", static_cast<double>(settings->time)}, {"values", settings->values}});
    else root.insert("settings", QJsonValue::Null);
    if (historyClearedMs > 0) root.insert("historyCleared", static_cast<double>(historyClearedMs));
    if (!historyRanges.isEmpty()) root.insert("historyRanges", rangesToJson(historyRanges));
    return compact(root);
}

std::optional<Snapshot> Snapshot::fromJson(const QByteArray &json)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject()) return std::nullopt;
    const QJsonObject root = document.object();
    if (root.value("format").toString() != DataFormat || root.value("v").toInt(-1) != 1) return std::nullopt;

    Snapshot snapshot;
    for (const QJsonValue &v : root.value("bookmarks").toArray()) {
        const QJsonObject o = v.toObject();
        const QString url = cleanUrl(o.value("url").toString());
        if (url.isEmpty()) continue;
        snapshot.bookmarks.append({url, o.value("title").toString().left(MaxTitle), num(o.value("time")), o.value("del").toBool(false)});
        if (snapshot.bookmarks.size() >= MaxBookmarks * 2) break;
    }
    for (const QJsonValue &v : root.value("history").toArray()) {
        const QJsonObject o = v.toObject();
        const QString url = cleanUrl(o.value("url").toString());
        if (url.isEmpty()) continue;
        snapshot.history.append({url, o.value("title").toString().left(MaxTitle), num(o.value("time"))});
        if (snapshot.history.size() >= MaxHistory) break;
    }
    snapshot.historyClearedMs = std::max<qint64>(0, num(root.value("historyCleared")));
    snapshot.historyRanges = rangesFromJson(root.value("historyRanges"));
    snapshot.history.erase(std::remove_if(snapshot.history.begin(), snapshot.history.end(),
        [&](const HistoryItem &h) { return h.time <= snapshot.historyClearedMs || coveredByRanges(snapshot.historyRanges, h.time); }),
        snapshot.history.end());
    const QJsonObject devices = root.value("devices").toObject();
    for (auto it = devices.constBegin(); it != devices.constEnd(); ++it) {
        if (!isValidDeviceId(it.key()) || !it.value().isObject() || snapshot.devices.size() >= MaxDevices) continue;
        const QJsonObject o = it.value().toObject();
        Device device{o.value("name").toString().left(40), num(o.value("time")), {}};
        for (const QJsonValue &t : o.value("tabs").toArray()) {
            const QJsonObject to = t.toObject();
            const QString url = cleanUrl(to.value("url").toString());
            if (url.isEmpty()) continue;
            device.tabs.append({url, to.value("title").toString().left(MaxTitle)});
            if (device.tabs.size() >= MaxTabs) break;
        }
        snapshot.devices.insert(it.key(), device);
    }
    const QJsonObject settings = root.value("settings").toObject();
    if (settings.value("values").isObject()) {
        QJsonObject values;
        const QJsonObject incoming = settings.value("values").toObject();
        for (auto it = incoming.constBegin(); it != incoming.constEnd(); ++it) {
            if (syncedSettingKeys().contains(it.key())) values.insert(it.key(), it.value());
        }
        snapshot.settings = SettingsBlock{num(settings.value("time")), values};
    }
    return snapshot;
}

// ---------- злиття ----------

Snapshot merge(const Snapshot &a, const Snapshot &b, qint64 nowMs)
{
    QHash<QString, Bookmark> bookmarks;
    for (const QList<Bookmark> *list : {&a.bookmarks, &b.bookmarks}) {
        for (const Bookmark &x : *list) {
            const auto old = bookmarks.constFind(x.url);
            if (old == bookmarks.constEnd() || x.time > old->time || (x.time == old->time && x.deleted && !old->deleted)) {
                const bool keepTitle = x.title.isEmpty() && old != bookmarks.constEnd() && !x.deleted;
                bookmarks.insert(x.url, keepTitle ? Bookmark{x.url, old->title, x.time, false} : x);
            }
        }
    }
    QList<Bookmark> alive, dead;
    for (const Bookmark &x : bookmarks) {
        if (!x.deleted) alive.append(x);
        else if (nowMs - x.time <= TombstoneTtlMs) dead.append(x);
    }
    sortNewestFirst(alive);
    sortNewestFirst(dead);
    alive = alive.mid(0, MaxBookmarks);
    dead = dead.mid(0, MaxBookmarks);

    const qint64 cleared = std::max(a.historyClearedMs, b.historyClearedMs);
    QList<HistoryRange> ranges;
    for (const QList<HistoryRange> *list : {&a.historyRanges, &b.historyRanges}) {
        for (const HistoryRange &r : *list) {
            if (nowMs - r.at > RangeTtlMs) continue;
            bool merged = false;
            for (HistoryRange &known : ranges) {
                if (known.from == r.from && known.to == r.to) { known.at = std::max(known.at, r.at); merged = true; }
            }
            if (!merged) ranges.append(r);
        }
    }
    std::sort(ranges.begin(), ranges.end(), [](const HistoryRange &x, const HistoryRange &y) {
        if (x.at != y.at) return x.at > y.at;
        return x.from != y.from ? x.from < y.from : x.to < y.to;
    });
    ranges = ranges.mid(0, MaxHistoryRanges);
    QHash<QString, HistoryItem> history;
    for (const QList<HistoryItem> *list : {&a.history, &b.history}) {
        for (const HistoryItem &x : *list) {
            if (x.time <= cleared || coveredByRanges(ranges, x.time)) continue;
            const auto old = history.constFind(x.url);
            if (old == history.constEnd() || x.time > old->time) {
                history.insert(x.url, (x.title.isEmpty() && old != history.constEnd()) ? HistoryItem{x.url, old->title, x.time} : x);
            }
        }
    }
    QList<HistoryItem> historyList = history.values();
    sortNewestFirst(historyList);
    historyList = historyList.mid(0, MaxHistory);

    QMap<QString, Device> devices;
    for (const QMap<QString, Device> *map : {&a.devices, &b.devices}) {
        for (auto it = map->cbegin(); it != map->cend(); ++it) {
            const auto old = devices.constFind(it.key());
            if (old == devices.constEnd() || it->time > old->time || (it->time == old->time && deviceKey(*it) > deviceKey(*old))) {
                devices.insert(it.key(), *it);
            }
        }
    }
    QList<QPair<QString, Device>> fresh;
    for (auto it = devices.cbegin(); it != devices.cend(); ++it) {
        if (nowMs - it->time <= DeviceTtlMs) fresh.append({it.key(), *it});
    }
    std::sort(fresh.begin(), fresh.end(), [](const auto &x, const auto &y) {
        return x.second.time != y.second.time ? x.second.time > y.second.time : x.first < y.first;
    });
    Snapshot result;
    result.bookmarks = alive + dead;
    result.history = historyList;
    result.historyClearedMs = cleared;
    result.historyRanges = ranges;
    for (int i = 0; i < fresh.size() && i < MaxDevices; ++i) result.devices.insert(fresh[i].first, fresh[i].second);
    result.settings = newerSettings(a.settings, b.settings);
    return result;
}

// ---------- налаштування ----------

const QSet<QString> &syncedSettingKeys()
{
    static const QSet<QString> keys{
        "homepage", "searchEngine", "httpsOnly", "sendGpc", "blockTrackers", "blockThirdPartyCookies", "restoreSession",
        "translateTarget", "translateOffer", "safeBrowsing", "sleepingTabs", "sleepAfterMinutes", "themeMode", "accentColor",
        "textZoom", "backgroundDim", "forceZoom", "offerSavePasswords", "fingerprintProtection", "approximateLocation",
        "permissionAutoRevokeDays", "downloadParts", "downloadConcurrent", "downloadLimitKbps", "downloadAutoSort",
        "ttsRate", "ttsPitch", "videoRate", "videoAutoFullscreen", "videoGestures", "videoPip", "videoBackground",
    };
    return keys;
}

QJsonObject extractSettings(const Settings &s)
{
    return QJsonObject{
        {"homepage", s.homepage}, {"searchEngine", s.searchEngine}, {"httpsOnly", s.httpsOnly}, {"sendGpc", s.sendGpc},
        {"blockTrackers", s.blockTrackers}, {"blockThirdPartyCookies", s.blockThirdPartyCookies},
        {"restoreSession", s.restoreSession}, {"translateTarget", s.translateTarget}, {"translateOffer", s.translateOffer},
        {"sleepingTabs", s.sleepingTabs}, {"sleepAfterMinutes", s.sleepAfterMinutes}, {"themeMode", s.themeMode},
        {"accentColor", s.accentColor}, {"backgroundDim", s.backgroundDim}, {"fingerprintProtection", s.fingerprintProtection},
        {"approximateLocation", s.approximateLocation}, {"permissionAutoRevokeDays", s.permissionAutoRevokeDays},
        {"downloadParts", s.downloadParts}, {"downloadConcurrent", s.downloadConcurrent},
        {"downloadLimitKbps", s.downloadLimitKbps}, {"downloadAutoSort", s.downloadAutoSort},
        {"videoRate", s.videoRate}, {"videoAutoFullscreen", s.videoAutoFullscreen}, {"videoGestures", s.videoGestures},
    };
}

Settings applySettings(Settings s, const QJsonObject &values)
{
    const auto boolean = [&](const char *key, bool &target) {
        const QJsonValue v = values.value(QLatin1String(key));
        if (v.isBool()) target = v.toBool();
    };
    const auto integer = [&](const char *key, int &target, int lo, int hi) {
        const QJsonValue v = values.value(QLatin1String(key));
        if (v.isDouble()) target = static_cast<int>(std::clamp(v.toDouble(), static_cast<double>(lo), static_cast<double>(hi)));
    };
    boolean("httpsOnly", s.httpsOnly);
    boolean("sendGpc", s.sendGpc);
    boolean("blockTrackers", s.blockTrackers);
    boolean("blockThirdPartyCookies", s.blockThirdPartyCookies);
    boolean("restoreSession", s.restoreSession);
    boolean("translateOffer", s.translateOffer);
    boolean("sleepingTabs", s.sleepingTabs);
    boolean("fingerprintProtection", s.fingerprintProtection);
    boolean("approximateLocation", s.approximateLocation);
    boolean("downloadAutoSort", s.downloadAutoSort);
    boolean("videoAutoFullscreen", s.videoAutoFullscreen);
    boolean("videoGestures", s.videoGestures);
    integer("videoRate", s.videoRate, 50, 300);
    integer("sleepAfterMinutes", s.sleepAfterMinutes, 1, 240);
    integer("backgroundDim", s.backgroundDim, 0, 80);
    integer("permissionAutoRevokeDays", s.permissionAutoRevokeDays, 0, 365);
    integer("downloadParts", s.downloadParts, 1, 8);
    integer("downloadConcurrent", s.downloadConcurrent, 1, 5);
    integer("downloadLimitKbps", s.downloadLimitKbps, 0, 100000);

    const QJsonValue home = values.value("homepage");
    if (home.isString()) {
        const QString text = home.toString();
        if (text.isEmpty() || !cleanUrl(text).isEmpty()) s.homepage = text;
    }
    const QJsonValue engine = values.value("searchEngine");
    if (engine.isString() && url::isValidSearchTemplate(engine.toString())) s.searchEngine = engine.toString();
    const QJsonValue target = values.value("translateTarget");
    if (target.isString() && translate::isSupportedLanguage(target.toString())) s.translateTarget = target.toString();
    const QJsonValue theme = values.value("themeMode");
    if (theme.isString() && (theme.toString() == "system" || theme.toString() == "light" || theme.toString() == "dark")) {
        s.themeMode = theme.toString();
    }
    static const QRegularExpression hexColor(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    const QJsonValue accent = values.value("accentColor");
    if (accent.isString() && hexColor.match(accent.toString()).hasMatch()) s.accentColor = accent.toString();
    return s;
}

bool settingsDiffer(const QJsonObject &incoming, const QJsonObject &current)
{
    for (auto it = incoming.constBegin(); it != incoming.constEnd(); ++it) {
        if (compactValue(it.value()) != compactValue(current.value(it.key()))) return true;
    }
    return false;
}

QString settingsHash(const QJsonObject &values)
{
    return QString::fromLatin1(QCryptographicHash::hash(compact(values), QCryptographicHash::Sha256).toHex());
}

// ---------- конфігурація і стан ----------

QByteArray Config::toJson() const
{
    return compact(QJsonObject{{"enabled", enabled}, {"folder", folder},
                               {"options", QJsonObject{{"bookmarks", options.bookmarks}, {"history", options.history},
                                                       {"tabs", options.tabs}, {"settings", options.settings}}},
                               {"auto", autoSync}, {"interval", intervalMinutes}});
}

Config Config::fromJson(const QByteArray &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    Config c;
    c.enabled = o.value("enabled").toBool(false);
    c.folder = o.value("folder").toString().left(2048);
    const QJsonObject opt = o.value("options").toObject();
    c.options = {opt.value("bookmarks").toBool(true), opt.value("history").toBool(true), opt.value("tabs").toBool(true),
                 opt.value("settings").toBool(true)};
    c.autoSync = o.value("auto").toBool(true);
    c.intervalMinutes = std::clamp(o.value("interval").toInt(15), 5, 1440);
    return c;
}

State State::create()
{
    State s;
    s.deviceId = QString::fromLatin1(randomBytes(8).toHex());
    return s;
}

QByteArray State::toJson() const
{
    QJsonArray synced;
    for (const QString &url : syncedBookmarks) synced.append(url);
    QJsonArray dead;
    for (const Bookmark &b : tombstones) dead.append(QJsonObject{{"url", b.url}, {"time", static_cast<double>(b.time)}});
    return compact(QJsonObject{{"deviceId", deviceId}, {"synced", synced}, {"tombstones", dead},
                               {"settingsHash", settingsHash}, {"settingsTime", static_cast<double>(settingsTime)},
                               {"last", static_cast<double>(lastSyncMs)}, {"historyCleared", static_cast<double>(historyClearedMs)},
                               {"historyRanges", rangesToJson(historyRanges)}});
}

State State::fromJson(const QByteArray &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (!isValidDeviceId(o.value("deviceId").toString())) return create();
    State s;
    s.deviceId = o.value("deviceId").toString();
    for (const QJsonValue &v : o.value("synced").toArray()) {
        if (v.isString()) s.syncedBookmarks.insert(v.toString());
    }
    for (const QJsonValue &v : o.value("tombstones").toArray()) {
        const QJsonObject e = v.toObject();
        if (!e.value("url").toString().isEmpty()) s.tombstones.append({e.value("url").toString(), {}, num(e.value("time")), true});
    }
    s.settingsHash = o.value("settingsHash").toString();
    s.settingsTime = num(o.value("settingsTime"));
    s.lastSyncMs = num(o.value("last"));
    s.historyClearedMs = std::max<qint64>(0, num(o.value("historyCleared")));
    s.historyRanges = rangesFromJson(o.value("historyRanges"));
    return s;
}

// ---------- обчислення синхронізації ----------

Outcome syncOnce(const Local &local, const std::optional<Snapshot> &remote, const State &state, const Options &options,
                 qint64 nowMs, const QString &deviceName)
{
    const Snapshot remoteSnap = remote.value_or(Snapshot{});

    Snapshot mine;
    if (options.bookmarks) {
        QSet<QString> liveUrls;
        for (const Record &r : local.bookmarks) {
            const QString url = cleanUrl(r.url);
            if (url.isEmpty()) continue;
            mine.bookmarks.append({url, r.title.left(MaxTitle), r.time, false});
            liveUrls.insert(url);
        }
        for (const QString &url : state.syncedBookmarks) {
            if (!liveUrls.contains(url)) mine.bookmarks.append({url, {}, nowMs, true});
        }
        mine.bookmarks += state.tombstones;
    }
    if (options.history) {
        for (const Record &r : local.history) {
            const QString url = cleanUrl(r.url);
            if (!url.isEmpty()) mine.history.append({url, r.title.left(MaxTitle), r.time});
        }
        mine.historyClearedMs = state.historyClearedMs;
        mine.historyRanges = state.historyRanges;
    }
    if (options.tabs) {
        Device device{deviceName.left(40), nowMs, {}};
        for (const Tab &t : local.tabs) {
            const QString url = cleanUrl(t.url);
            if (!url.isEmpty() && device.tabs.size() < MaxTabs) device.tabs.append({url, t.title.left(MaxTitle)});
        }
        mine.devices.insert(state.deviceId, device);
    }

    const QJsonObject localValues = extractSettings(local.settings);
    const QString localHash = settingsHash(localValues);
    qint64 localTime;
    if (localHash == state.settingsHash) localTime = state.settingsTime;
    else if (state.settingsHash.isEmpty() && remoteSnap.settings) localTime = 0; // перша синхронізація: хмара важливіша
    else localTime = nowMs;
    if (options.settings) {
        // Ключі іншої платформи з хмари зберігаємо, якщо перемагають наші значення.
        QJsonObject values = remoteSnap.settings ? remoteSnap.settings->values : QJsonObject{};
        for (auto it = localValues.constBegin(); it != localValues.constEnd(); ++it) values.insert(it.key(), it.value());
        mine.settings = SettingsBlock{localTime, values};
    }

    Outcome out;
    out.toWrite = merge(mine, remoteSnap, nowMs);

    QSet<QString> localBookmarkUrls, localHistoryUrls;
    for (const Record &r : local.bookmarks) localBookmarkUrls.insert(r.url);
    for (const Record &r : local.history) localHistoryUrls.insert(r.url);

    QList<Bookmark> dead;
    QSet<QString> liveSet;
    for (const Bookmark &b : out.toWrite.bookmarks) {
        if (b.deleted) dead.append(b);
        else liveSet.insert(b.url);
    }
    if (options.bookmarks) {
        out.applyBookmarks = true;
        for (const Bookmark &b : out.toWrite.bookmarks) {
            if (b.deleted) {
                if (localBookmarkUrls.contains(b.url)) out.bookmarksRemoved.insert(b.url);
            } else {
                out.bookmarksLive.append({b.url, b.title, b.time});
                if (!localBookmarkUrls.contains(b.url)) ++out.stats.bookmarksAdded;
            }
        }
        out.stats.bookmarksRemoved = out.bookmarksRemoved.size();
    }
    if (options.history) {
        out.applyHistory = true;
        for (const HistoryRange &r : out.toWrite.historyRanges) {
            if (!state.historyRanges.contains(r)) out.historyRangesToApply.append(r);
        }
        if (out.toWrite.historyClearedMs > state.historyClearedMs) out.historyClearedBefore = out.toWrite.historyClearedMs;
        for (const HistoryItem &h : out.toWrite.history) {
            out.historyLive.append({h.url, h.title, h.time});
            if (!localHistoryUrls.contains(h.url)) ++out.stats.historyAdded;
        }
    }

    QString newHash = localHash;
    qint64 newTime = localTime;
    if (options.settings && out.toWrite.settings) {
        // Застосовуємо лише ключі, що відрізняються від поточних і мають значення в блоці (інша платформа може мати менше ключів).
        if (settingsDiffer(out.toWrite.settings->values, localValues)) {
            const Settings applied = applySettings(local.settings, out.toWrite.settings->values);
            if (settingsDiffer(extractSettings(applied), localValues)) {
                out.settings = applied;
                out.stats.settingsApplied = true;
                newHash = settingsHash(extractSettings(applied));
            }
        }
        newTime = out.toWrite.settings->time;
    }

    out.state = state;
    if (options.history) {
        out.state.historyClearedMs = out.toWrite.historyClearedMs;
        out.state.historyRanges = out.toWrite.historyRanges;
    }
    if (options.bookmarks) {
        out.state.syncedBookmarks = liveSet;
        out.state.tombstones = dead;
    }
    if (options.settings) {
        out.state.settingsHash = newHash;
        out.state.settingsTime = newTime;
    }
    out.state.lastSyncMs = nowMs;
    return out;
}

QList<QPair<QString, Device>> otherDevices(const Snapshot &snapshot, const QString &selfId)
{
    QList<QPair<QString, Device>> result;
    for (auto it = snapshot.devices.cbegin(); it != snapshot.devices.cend(); ++it) {
        if (it.key() != selfId && !it->tabs.isEmpty()) result.append({it.key(), *it});
    }
    std::sort(result.begin(), result.end(), [](const auto &x, const auto &y) { return x.second.time > y.second.time; });
    return result;
}

// ---------- шифрування ----------

QByteArray seal(const QByteArray &plain, const QString &passphrase, int iterations, const QByteArray &saltIn, const QByteArray &ivIn)
{
    if (passphrase.size() < MinPassphrase || iterations < MinIterations || iterations > MaxIterations) return {};
    const QByteArray salt = saltIn.isEmpty() ? randomBytes(16) : saltIn;
    const QByteArray iv = ivIn.isEmpty() ? randomBytes(12) : ivIn;
    const auto sealed = privacy::aesGcmSeal(deriveKey(passphrase, salt, iterations), iv, Aad, plain);
    if (!sealed) return {};
    return compact(QJsonObject{{"format", "dmu-sync"}, {"v", 1}, {"kdf", "PBKDF2-HMAC-SHA256"}, {"iter", iterations},
                               {"salt", QString::fromLatin1(salt.toBase64())}, {"iv", QString::fromLatin1(iv.toBase64())},
                               {"ct", QString::fromLatin1(sealed->toBase64())}});
}

OpenResult open(const QByteArray &file, const QString &passphrase)
{
    if (file.size() > MaxFileBytes) return Invalid{QStringLiteral("Файл завеликий")};
    const QJsonDocument document = QJsonDocument::fromJson(file);
    const QJsonObject o = document.object();
    if (!document.isObject() || o.value("format").toString() != QLatin1String("dmu-sync")) {
        return Invalid{QStringLiteral("Це не файл синхронізації DMU")};
    }
    if (o.value("v").toInt(-1) != 1) return Invalid{QStringLiteral("Непідтримувана версія файлу")};
    const int iterations = o.value("iter").toInt(0);
    if (iterations < MinIterations || iterations > MaxIterations) return Invalid{QStringLiteral("Некоректні параметри ключа")};
    bool okSalt = false, okIv = false, okCt = false;
    const QByteArray salt = decodeB64(o.value("salt"), &okSalt);
    const QByteArray iv = decodeB64(o.value("iv"), &okIv);
    const QByteArray ct = decodeB64(o.value("ct"), &okCt);
    if (!okSalt || !okIv || !okCt || salt.size() != 16 || iv.size() != 12 || ct.size() < 16) {
        return Invalid{QStringLiteral("Пошкоджений файл")};
    }
    const auto plain = privacy::aesGcmOpen(deriveKey(passphrase, salt, iterations), iv, Aad, ct);
    if (!plain) return WrongPassphrase{};
    return *plain;
}

} // namespace dmu::sync
