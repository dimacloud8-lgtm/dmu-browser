#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>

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

signals:
    void changed();

private:
    void load();
    void save() const;

    QString path_;
    QList<Entry> entries_;
};

} // namespace dmu
