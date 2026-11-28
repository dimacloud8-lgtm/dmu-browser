#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

namespace dmu::containers {

// An isolated browsing space: its own cookies, storage and cache, like a separate browser profile that lives in one
// window ("Робота", "Особисте", "Покупки"). A tab opened in a container never shares data with other containers.
struct Container {
    QString id;    // "c" + hex: also the name of the folder, so it is validated strictly
    QString name;
    int color{0};  // index into the colour palette (0..7)
};

class ContainerStore
{
public:
    static constexpr int MaxContainers = 8;
    static constexpr int MaxNameLength = 24;
    static constexpr int PaletteSize = 8;

    static bool isValidId(const QString &id);

    const QList<Container> &items() const { return items_; }
    const Container *find(const QString &id) const;
    int count() const { return static_cast<int>(items_.size()); }

    // Returns the id of the new container, or an empty string (empty/duplicate name, limit reached).
    QString add(const QString &name, int color);
    // Removes the container from the list and remembers its folder for deletion at the next start.
    bool remove(const QString &id);
    bool rename(const QString &id, const QString &name);

    // Rules "site -> container": the registrable domain of a host decides ("mail.bank.ua" -> "bank.ua").
    static constexpr int MaxRules = 200;
    static QString siteForHost(const QString &host);          // "" for IP addresses and single labels
    bool setRule(const QString &host, const QString &containerId);  // false: unknown container, no site, or limit
    bool removeRule(const QString &host);
    QString ruleFor(const QString &host) const;               // container id or empty
    int ruleCount() const { return static_cast<int>(rules_.size()); }

    // Should this navigation move to another container? Only when a rule names a different, existing container.
    // Pop-ups never move (a sign-in window needs its opener) and neither do reloads or history navigation.
    enum class Navigation { Typed, LinkClicked, Other };
    QString redirectTarget(const QString &host, const QString &currentContainer, bool popup, Navigation how) const;

    QStringList takePendingDeletes();  // folders to delete now (returns and clears the list)

    QByteArray toJson() const;
    bool loadJson(const QByteArray &data);

private:
    QList<Container> items_;
    QStringList pendingDelete_;
    QHash<QString, QString> rules_;  // site -> container id
};

} // namespace dmu::containers
