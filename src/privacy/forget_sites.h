#pragma once

#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace dmu::privacy {

// Sites whose data (cookies and page storage) is erased when the last tab of the site is closed. Sites are kept as
// registrable domains ("example.com"), see siteOf().
class ForgetSites
{
public:
    static constexpr int MaxSites = 300;

    bool contains(const QString &site) const { return sites_.contains(site); }
    bool containsUrl(const QUrl &url) const;
    // Returns false when the value is not a usable site or the list is full.
    bool add(const QString &site);
    bool remove(const QString &site) { return sites_.remove(site); }
    bool toggleUrl(const QUrl &url, bool *nowForgotten = nullptr);
    QStringList sites() const;
    int count() const { return static_cast<int>(sites_.size()); }

    static QString siteOfUrl(const QUrl &url);  // empty for non-web pages and bare IP addresses

    bool loadFromFile(const QString &path);
    bool saveToFile(const QString &path) const;

private:
    QSet<QString> sites_;
};

// JavaScript that erases what the page of the current origin stored (local/session storage, IndexedDB, Cache API).
QString storageWipeScript();

} // namespace dmu::privacy
