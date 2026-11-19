#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <optional>
#include <utility>
#include <QUrl>

#include "privacy/permission_ledger.h"

namespace dmu {

enum class PermissionDecision { Ask, Allow, Deny };

// Remembered per-site answers to permission requests (camera, microphone,
// location, notifications...). Stored per origin; screen sharing, mouse lock and
// clipboard access can be remembered as "deny" only, never as "allow".
class PermissionStore final : public QObject
{
    Q_OBJECT

public:
    struct Entry {
        QString origin;   // "https://example.com"
        QString key;      // "camera", "microphone", ...
        PermissionDecision decision{PermissionDecision::Ask};
    };

    // An empty path keeps everything in memory (private windows).
    explicit PermissionStore(QString path, QObject *parent = nullptr);

    static QString originKey(const QUrl &origin);
    static bool canRememberAllow(const QString &key);
    static QString label(const QString &key);  // Ukrainian description

    PermissionDecision decision(const QUrl &origin, const QString &key) const;
    // Returns false when the combination is not allowed (e.g. remembering "allow" for screen sharing).
    bool set(const QUrl &origin, const QString &key, PermissionDecision decision);
    bool remove(const QString &origin, const QString &key);
    void clear();
    const QList<Entry> &entries() const { return entries_; }

    // Usage bookkeeping for auto-revoke and temporary grants (stored beside the rules file).
    // Marks a remembered "allow" as used now.
    void touch(const QUrl &origin, const QString &key);
    // Remembers "allow" for `durationMs` only; the sweep removes it afterwards.
    bool allowTemporarily(const QUrl &origin, const QString &key, qint64 durationMs);
    std::optional<privacy::PermissionLedger::Entry> usage(const QString &origin, const QString &key) const;
    // Removes expired temporary grants and "allow" rules idle for `unusedDays` (0 = idle check off).
    // Returns the revoked (origin, key) pairs.
    QList<std::pair<QString, QString>> sweep(int unusedDays);

signals:
    void changed();

private:
    void load();
    void save() const;
    void saveLedger() const;
    privacy::PermissionLedger::AllowedMap allowedMap() const;

    QString path_;
    QString ledgerPath_;
    QList<Entry> entries_;
    privacy::PermissionLedger ledger_;
};

} // namespace dmu
