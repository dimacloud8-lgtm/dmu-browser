#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QList>
#include <QMap>
#include <QString>
#include <optional>

namespace dmu::tabs {

constexpr int PaletteSize = 8;
constexpr int MaxGroups = 20;
constexpr int MaxNameLength = 40;
constexpr int MaxCategoryLength = 24;
constexpr int NoGroup = 0;

struct TabGroup {
    int id{0};
    QString name;
    int color{0}; // index into the UI palette
    QString category;
};

QString cleanLabel(const QString &text, int maxLength);

// Group definitions; the assignment of tabs to groups lives with the tabs.
class TabGroups
{
public:
    TabGroups() = default;
    explicit TabGroups(const QList<TabGroup> &initial);

    QList<TabGroup> groups() const { return items_.values(); } // ordered by id = creation order
    std::optional<TabGroup> get(int id) const;
    QStringList categories() const;

    std::optional<TabGroup> create(const QString &name, int color, const QString &category = {});
    bool update(int id, const std::optional<QString> &name, const std::optional<int> &color, const std::optional<QString> &category);
    bool remove(int id) { return items_.remove(id) > 0; }

    QJsonArray toJson() const;
    static TabGroups fromJson(const QJsonArray &array);

private:
    static TabGroup normalized(TabGroup g);
    QMap<int, TabGroup> items_;
    int nextId_{1};
};

struct SavedTab {
    QString url;
    QString title;
    int group{-1}; // index into Workspace::groups or -1
    bool pinned{false};
};

struct SavedGroup {
    QString name;
    int color{0};
    QString category;
};

struct Workspace {
    QString id;
    QString name;
    int color{0};
    QList<SavedTab> tabs;
    QList<SavedGroup> groups;
    int selected{0};
    qint64 updatedAt{0};
};

// Whole session in one file ("dmu-session", v1): the tabs in order with titles, groups with colours, pinned tabs and
// the selected tab. Only web pages are kept; everything read from the file is validated.
constexpr int MaxSessionTabs = 500;
constexpr int MaxSessionGroups = 100;
QByteArray sessionFileToJson(const Workspace &session);
std::optional<Workspace> sessionFileFromJson(const QByteArray &data);

constexpr int MaxWorkspaces = 30;
constexpr int MaxWorkspaceTabs = 100;

class WorkspaceStore
{
public:
    // Only web pages are stored: internal, file and script URLs are not restored from a workspace.
    static bool isSavable(const QString &url);

    QList<Workspace> all() const; // sorted by name
    std::optional<Workspace> get(const QString &id) const;
    QString activeId() const { return activeId_; }
    QString newId() const;

    std::optional<Workspace> save(Workspace ws); // nullopt: limit reached
    bool rename(const QString &id, const QString &name);
    bool remove(const QString &id);
    bool setActive(const QString &id);

    QJsonDocument toJson() const;
    static WorkspaceStore fromJson(const QJsonDocument &document);

private:
    QMap<QString, Workspace> items_;
    QString activeId_;
};

} // namespace dmu::tabs
