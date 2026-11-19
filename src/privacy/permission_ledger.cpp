#include "permission_ledger.h"

#include <QJsonArray>
#include <QJsonObject>

namespace dmu::privacy {

std::optional<PermissionLedger::Entry> PermissionLedger::entry(const QString &origin, const QString &permission) const
{
    const auto it = entries_.constFind(key(origin, permission));
    return it == entries_.cend() ? std::nullopt : std::optional<Entry>(*it);
}

void PermissionLedger::onGranted(const QString &origin, const QString &permission, qint64 now, qint64 expiresAt)
{
    entries_.insert(key(origin, permission), {now, now, expiresAt});
}

void PermissionLedger::touch(const QString &origin, const QString &permission, qint64 now)
{
    const auto it = entries_.find(key(origin, permission));
    if (it != entries_.end()) it->lastUsedAt = now;
}

void PermissionLedger::forget(const QString &origin, const QString &permission)
{
    entries_.remove(key(origin, permission));
}

void PermissionLedger::seedMissing(const AllowedMap &allowed, qint64 now)
{
    for (auto it = allowed.cbegin(); it != allowed.cend(); ++it) {
        for (const QString &permission : it.value()) {
            const QString k = key(it.key(), permission);
            if (!entries_.contains(k)) entries_.insert(k, {now, now, 0});
        }
    }
}

QList<std::pair<QString, QString>> PermissionLedger::due(qint64 now, int unusedDays, const AllowedMap &allowed) const
{
    QList<std::pair<QString, QString>> result;
    const qint64 limit = static_cast<qint64>(unusedDays) * DayMs;
    for (auto it = allowed.cbegin(); it != allowed.cend(); ++it) {
        for (const QString &permission : it.value()) {
            const auto e = entry(it.key(), permission);
            if (!e) continue;
            const bool expired = e->expiresAt > 0 && e->expiresAt <= now;
            const bool idle = unusedDays > 0 && now - e->lastUsedAt >= limit;
            if (expired || idle) result.append({it.key(), permission});
        }
    }
    return result;
}

QJsonDocument PermissionLedger::toJson() const
{
    QJsonObject object;
    for (auto it = entries_.cbegin(); it != entries_.cend(); ++it) {
        object.insert(it.key(), QJsonArray{static_cast<double>(it->grantedAt), static_cast<double>(it->lastUsedAt),
                                           static_cast<double>(it->expiresAt)});
    }
    return QJsonDocument(object);
}

PermissionLedger PermissionLedger::fromJson(const QJsonDocument &document)
{
    PermissionLedger ledger;
    const QJsonObject root = document.object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        const QJsonArray a = it.value().toArray();
        if (a.size() < 3 || !it.key().contains(QLatin1Char('|'))) continue;
        ledger.entries_.insert(it.key(), {static_cast<qint64>(a.at(0).toDouble()), static_cast<qint64>(a.at(1).toDouble()),
                                          static_cast<qint64>(a.at(2).toDouble())});
    }
    return ledger;
}

} // namespace dmu::privacy
