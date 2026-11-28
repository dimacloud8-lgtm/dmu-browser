#pragma once

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>

#include <optional>

namespace dmu::tabs {

// A tab that was archived after a long time without use.
struct ArchivedTab {
    QString url;
    QString title;
    QString group;           // name of the group it belonged to (may be empty)
    qint64 archivedAtMs{0};
    qint64 lastActiveMs{0};
};

// What the archiver knows about an open tab.
struct StaleCandidate {
    QString url;
    bool pinned{false};
    bool current{false};
    bool internal{false};
    qint64 lastActiveMs{0};  // 0: unknown
};

// Indexes of the tabs to archive: web pages not used for `days` days. Pinned, selected, internal tabs and tabs with
// an unknown time of last use are never touched; days <= 0 means "off".
QList<int> selectStaleTabs(const QList<StaleCandidate> &tabs, qint64 nowMs, int days);

class TabArchive
{
public:
    static constexpr int MaxEntries = 1000;

    // Adds (or refreshes) a tab; only web addresses are accepted. Returns false for anything else.
    bool add(const ArchivedTab &tab);
    bool remove(const QString &url);
    QList<ArchivedTab> recent(int count) const;                      // newest archived first
    QList<ArchivedTab> search(const QString &query, int limit) const;  // title or address contains every word
    int count() const { return static_cast<int>(entries_.size()); }
    void clear() { entries_.clear(); }

    QByteArray toJson() const;
    bool loadJson(const QByteArray &data);

private:
    QList<ArchivedTab> entries_;
};

// A group that was closed together with its tabs, so that it can be brought back whole.
struct ClosedGroup {
    QString name;
    int color{0};
    QString category;
    QList<QPair<QString, QString>> tabs;  // address, title
    qint64 closedAtMs{0};
};

class ClosedGroups
{
public:
    static constexpr int MaxGroups = 20;
    static constexpr int MaxTabsPerGroup = 100;

    // Groups without web tabs are not worth remembering. Returns false then.
    bool add(ClosedGroup group);
    QList<ClosedGroup> groups() const { return groups_; }  // newest first
    // Removes and returns the group at `index` (reopening it).
    std::optional<ClosedGroup> take(int index);
    int count() const { return static_cast<int>(groups_.size()); }

    QByteArray toJson() const;
    bool loadJson(const QByteArray &data);

private:
    QList<ClosedGroup> groups_;
};

bool isArchivable(const QString &url);  // http(s) with a host

} // namespace dmu::tabs
