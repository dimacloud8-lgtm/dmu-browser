#pragma once

#include <QJsonDocument>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <optional>

namespace dmu::tabs {

struct OfflineEntry {
    QString id;
    QString url;
    QString title;
    QString file; // bare file name inside the offline folder
    qint64 savedAt{0};
    qint64 bytes{0};
    bool automatic{false};
};

// Pages saved for offline reading, sites saved automatically, and URLs requested while offline.
// Pure logic: the caller creates and deletes files, using the lists returned here.
class OfflineCatalog
{
public:
    static constexpr int MaxEntries = 200;
    static constexpr qint64 MaxBytes = 300LL * 1024 * 1024;
    static constexpr int MaxAutoHosts = 50;
    static constexpr int MaxPending = 50;
    static constexpr qint64 AutoIntervalMs = 6LL * 60 * 60 * 1000;

    static bool isSavable(const QString &url);

    QList<OfflineEntry> all() const; // newest first
    QStringList autoHosts() const { return hosts_.values(); }
    QStringList pending() const { return queue_; }
    qint64 totalBytes() const;

    std::optional<OfflineEntry> get(const QString &id) const;
    std::optional<OfflineEntry> findByUrl(const QString &url) const;
    QString newId(qint64 now) const;

    // Returns the entries whose files must be deleted (replaced copies and evictions).
    QList<OfflineEntry> add(const OfflineEntry &entry);
    std::optional<OfflineEntry> remove(const QString &id);
    QList<OfflineEntry> clear();

    bool addAutoHost(const QString &host);
    void removeAutoHost(const QString &host);
    bool isAutoHost(const QString &url) const;
    bool shouldAutoSave(const QString &url, qint64 now) const;

    bool enqueue(const QString &url);
    void removePending(const QString &url) { queue_.removeAll(url); }
    QStringList drainPending();

    QJsonDocument toJson() const;
    static OfflineCatalog fromJson(const QJsonDocument &document);

private:
    QMap<QString, OfflineEntry> items_;
    QSet<QString> hosts_;
    QStringList queue_;
};

} // namespace dmu::tabs
