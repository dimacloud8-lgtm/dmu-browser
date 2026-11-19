#pragma once

#include <QHash>
#include <QJsonDocument>
#include <QList>
#include <QString>
#include <optional>
#include <utility>

namespace dmu::privacy {

// Usage bookkeeping for remembered "allow" decisions: when granted, last used and (for temporary access)
// when the grant expires. Pure logic: the caller supplies the clock and applies the result.
class PermissionLedger
{
public:
    struct Entry {
        qint64 grantedAt{0};
        qint64 lastUsedAt{0};
        qint64 expiresAt{0}; // 0 = never
    };
    // origin -> permission keys currently allowed
    using AllowedMap = QHash<QString, QList<QString>>;

    static constexpr qint64 DayMs = 86'400'000;

    std::optional<Entry> entry(const QString &origin, const QString &permission) const;
    void onGranted(const QString &origin, const QString &permission, qint64 now, qint64 expiresAt = 0);
    void touch(const QString &origin, const QString &permission, qint64 now);
    void forget(const QString &origin, const QString &permission);
    void clear() { entries_.clear(); }

    // Rules that predate the ledger start "now" (never revoked retroactively).
    void seedMissing(const AllowedMap &allowed, qint64 now);
    // (origin, permission) pairs to revoke: expired, or unused for `unusedDays` (0 = idle check off).
    QList<std::pair<QString, QString>> due(qint64 now, int unusedDays, const AllowedMap &allowed) const;

    QJsonDocument toJson() const;
    static PermissionLedger fromJson(const QJsonDocument &document);

private:
    static QString key(const QString &origin, const QString &permission) { return origin + QLatin1Char('|') + permission; }
    QHash<QString, Entry> entries_;
};

} // namespace dmu::privacy
