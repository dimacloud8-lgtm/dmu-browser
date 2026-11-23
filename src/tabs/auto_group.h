#pragma once

#include <QList>
#include <QString>
#include <QUrl>

namespace dmu::tabs {

struct AutoGroupTab {
    QUrl url;
    QString title;
};

struct AutoGroupSuggestion {
    QString name;      // shown on the group
    QString category;  // topic ("Відео", …) or empty for a group made of one site
    int color{0};      // index into the palette
    QList<int> tabs;   // indexes into the input list
};

// Groups tabs by topic without any network access: known services map to a topic (video, social networks, development,
// shopping, news, mail and documents); other sites form a group when at least two tabs belong to the same site.
// A group needs `minimum` tabs (default 2); everything else stays ungrouped. Order and colours are deterministic.
QList<AutoGroupSuggestion> suggestGroups(const QList<AutoGroupTab> &tabs, int minimum = 2);

// Topic of a site ("youtube.com" -> "Відео"), empty when unknown.
QString topicOfSite(const QString &site);

} // namespace dmu::tabs
