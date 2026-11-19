#include "permission_store.h"

#include "core/json_io.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>

#include <algorithm>

namespace dmu {

namespace {
constexpr int MaximumEntries = 2000;

bool knownKey(const QString &key)
{
    static const QStringList keys{"notifications", "geolocation", "microphone", "camera", "camera+microphone",
                                  "screen", "screen+audio", "clipboard", "mouselock", "other"};
    return keys.contains(key);
}
} // namespace

PermissionStore::PermissionStore(QString path, QObject *parent) : QObject(parent), path_(std::move(path))
{
    if (!path_.isEmpty()) {
        ledgerPath_ = path_.endsWith(QLatin1String(".json")) ? path_.chopped(5) + QStringLiteral("-usage.json")
                                                             : path_ + QStringLiteral(".usage");
    }
    load();
}

QString PermissionStore::originKey(const QUrl &origin)
{
    QUrl url = origin;
    url.setPath(QString());
    url.setQuery(QString());
    url.setFragment(QString());
    url.setUserInfo(QString());
    return url.toString(QUrl::FullyEncoded).toLower();
}

bool PermissionStore::canRememberAllow(const QString &key)
{
    return key != QLatin1String("screen") && key != QLatin1String("screen+audio")
        && key != QLatin1String("mouselock") && key != QLatin1String("clipboard")
        && key != QLatin1String("other");
}

QString PermissionStore::label(const QString &key)
{
    static const QMap<QString, QString> labels{
        {"notifications", "Сповіщення"}, {"geolocation", "Геолокація"}, {"microphone", "Мікрофон"},
        {"camera", "Камера"}, {"camera+microphone", "Камера та мікрофон"}, {"screen", "Запис екрана"},
        {"screen+audio", "Запис екрана та звуку"}, {"clipboard", "Буфер обміну"},
        {"mouselock", "Блокування курсора"}, {"other", "Інша функція"}};
    return labels.value(key, key);
}

PermissionDecision PermissionStore::decision(const QUrl &origin, const QString &key) const
{
    const QString origin_ = originKey(origin);
    for (const Entry &entry : entries_) {
        if (entry.origin == origin_ && entry.key == key) return entry.decision;
    }
    return PermissionDecision::Ask;
}

bool PermissionStore::set(const QUrl &origin, const QString &key, PermissionDecision decision)
{
    const QString site = originKey(origin);
    if (site.isEmpty() || !knownKey(key) || origin.host().isEmpty()) return false;
    if (decision == PermissionDecision::Allow && !canRememberAllow(key)) return false;
    if (decision == PermissionDecision::Ask) return remove(site, key);

    for (Entry &entry : entries_) {
        if (entry.origin == site && entry.key == key) {
            if (entry.decision == decision) return true;
            entry.decision = decision;
            if (decision == PermissionDecision::Allow) ledger_.onGranted(site, key, QDateTime::currentMSecsSinceEpoch());
            else ledger_.forget(site, key);
            save();
            saveLedger();
            emit changed();
            return true;
        }
    }
    if (entries_.size() >= MaximumEntries) return false;
    entries_.append({site, key, decision});
    if (decision == PermissionDecision::Allow) ledger_.onGranted(site, key, QDateTime::currentMSecsSinceEpoch());
    save();
    saveLedger();
    emit changed();
    return true;
}

bool PermissionStore::remove(const QString &origin, const QString &key)
{
    const qsizetype removed = entries_.removeIf(
        [&](const Entry &entry) { return entry.origin == origin && entry.key == key; });
    if (removed == 0) return false;
    ledger_.forget(origin, key);
    save();
    saveLedger();
    emit changed();
    return true;
}

void PermissionStore::clear()
{
    if (entries_.isEmpty()) return;
    entries_.clear();
    ledger_.clear();
    save();
    saveLedger();
    emit changed();
}

void PermissionStore::load()
{
    if (path_.isEmpty()) return;
    const auto document = readJsonFile(path_);
    if (!document || !document->isArray()) return;
    for (const QJsonValue &value : document->array()) {
        const QJsonObject object = value.toObject();
        const QString origin = object.value("origin").toString();
        const QString key = object.value("key").toString();
        const QString decision = object.value("decision").toString();
        if (origin.isEmpty() || !knownKey(key) || entries_.size() >= MaximumEntries) continue;
        const QUrl url(origin, QUrl::StrictMode);
        if (!url.isValid() || url.host().isEmpty() || originKey(url) != origin) continue;
        if (decision == QLatin1String("allow") && canRememberAllow(key)) {
            entries_.append({origin, key, PermissionDecision::Allow});
        } else if (decision == QLatin1String("deny")) {
            entries_.append({origin, key, PermissionDecision::Deny});
        }
    }
    if (const auto usage = readJsonFile(ledgerPath_)) ledger_ = privacy::PermissionLedger::fromJson(*usage);
    // Rules that predate the ledger start counting now: nothing is revoked retroactively.
    ledger_.seedMissing(allowedMap(), QDateTime::currentMSecsSinceEpoch());
}

privacy::PermissionLedger::AllowedMap PermissionStore::allowedMap() const
{
    privacy::PermissionLedger::AllowedMap map;
    for (const Entry &entry : entries_) {
        if (entry.decision == PermissionDecision::Allow) map[entry.origin].append(entry.key);
    }
    return map;
}

void PermissionStore::saveLedger() const
{
    if (!ledgerPath_.isEmpty()) writeJsonAtomic(ledgerPath_, ledger_.toJson());
}

void PermissionStore::touch(const QUrl &origin, const QString &key)
{
    ledger_.touch(originKey(origin), key, QDateTime::currentMSecsSinceEpoch());
    saveLedger();
}

bool PermissionStore::allowTemporarily(const QUrl &origin, const QString &key, qint64 durationMs)
{
    if (durationMs <= 0 || !set(origin, key, PermissionDecision::Allow)) return false;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    ledger_.onGranted(originKey(origin), key, now, now + durationMs);
    saveLedger();
    return true;
}

std::optional<privacy::PermissionLedger::Entry> PermissionStore::usage(const QString &origin, const QString &key) const
{
    return ledger_.entry(origin, key);
}

QList<std::pair<QString, QString>> PermissionStore::sweep(int unusedDays)
{
    const auto due = ledger_.due(QDateTime::currentMSecsSinceEpoch(), unusedDays, allowedMap());
    for (const auto &[origin, key] : due) remove(origin, key);
    return due;
}

void PermissionStore::save() const
{
    if (path_.isEmpty()) return;
    QJsonArray array;
    for (const Entry &entry : entries_) {
        array.append(QJsonObject{{"origin", entry.origin}, {"key", entry.key},
                                 {"decision", entry.decision == PermissionDecision::Allow ? "allow" : "deny"}});
    }
    writeJsonAtomic(path_, QJsonDocument(array));
}

} // namespace dmu
