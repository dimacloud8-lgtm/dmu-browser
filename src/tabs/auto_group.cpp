#include "auto_group.h"

#include "privacy/site_utils.h"
#include "tabs/tab_groups.h"

#include <QHash>
#include <QMap>

namespace dmu::tabs {

namespace {

struct Entry { const char *site; const char *topic; };

// Registrable domains, see privacy::siteOf. Sites of one topic end up in one group.
constexpr Entry Topics[] = {
    {"youtube.com", "Відео"}, {"youtu.be", "Відео"}, {"twitch.tv", "Відео"}, {"vimeo.com", "Відео"},
    {"netflix.com", "Відео"}, {"rutube.ru", "Відео"}, {"dailymotion.com", "Відео"},
    {"facebook.com", "Соцмережі"}, {"instagram.com", "Соцмережі"}, {"x.com", "Соцмережі"}, {"twitter.com", "Соцмережі"},
    {"linkedin.com", "Соцмережі"}, {"reddit.com", "Соцмережі"}, {"tiktok.com", "Соцмережі"}, {"t.me", "Соцмережі"},
    {"telegram.org", "Соцмережі"}, {"threads.net", "Соцмережі"}, {"discord.com", "Соцмережі"},
    {"github.com", "Розробка"}, {"gitlab.com", "Розробка"}, {"stackoverflow.com", "Розробка"}, {"bitbucket.org", "Розробка"},
    {"npmjs.com", "Розробка"}, {"pypi.org", "Розробка"}, {"developer.mozilla.org", "Розробка"}, {"doc.qt.io", "Розробка"},
    {"amazon.com", "Покупки"}, {"ebay.com", "Покупки"}, {"aliexpress.com", "Покупки"}, {"olx.ua", "Покупки"},
    {"rozetka.com.ua", "Покупки"}, {"prom.ua", "Покупки"}, {"allegro.pl", "Покупки"}, {"temu.com", "Покупки"},
    {"bbc.com", "Новини"}, {"bbc.co.uk", "Новини"}, {"cnn.com", "Новини"}, {"nytimes.com", "Новини"},
    {"theguardian.com", "Новини"}, {"pravda.com.ua", "Новини"}, {"unian.ua", "Новини"}, {"suspilne.media", "Новини"},
    {"reuters.com", "Новини"}, {"ukr.net", "Новини"}, {"rbc.ua", "Новини"}, {"epravda.com.ua", "Новини"},
    {"mail.google.com", "Пошта й документи"}, {"docs.google.com", "Пошта й документи"}, {"drive.google.com", "Пошта й документи"},
    {"outlook.com", "Пошта й документи"}, {"office.com", "Пошта й документи"}, {"notion.so", "Пошта й документи"},
    {"proton.me", "Пошта й документи"}, {"gmail.com", "Пошта й документи"},
};

} // namespace

QString topicOfSite(const QString &site)
{
    for (const Entry &entry : Topics) {
        if (site == QLatin1String(entry.site)) return QString::fromUtf8(entry.topic);
    }
    return {};
}

QList<AutoGroupSuggestion> suggestGroups(const QList<AutoGroupTab> &tabs, int minimum)
{
    // key -> tab indexes, in the order the keys first appear
    QList<QString> order;
    QHash<QString, QList<int>> members;
    QHash<QString, QString> topicOfKey;
    for (int i = 0; i < tabs.size(); ++i) {
        const QUrl &url = tabs.at(i).url;
        if (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")) continue;
        const QString host = url.host().toLower();
        if (host.isEmpty()) continue;
        // a service with its own sub-domain entry ("mail.google.com") wins over its registrable domain
        QString site = privacy::siteOf(host);
        QString topic = topicOfSite(host);
        if (topic.isEmpty()) topic = topicOfSite(site);
        const QString key = topic.isEmpty() ? QStringLiteral("site:") + site : QStringLiteral("topic:") + topic;
        if (!members.contains(key)) {
            order.append(key);
            topicOfKey.insert(key, topic);
        }
        members[key].append(i);
    }
    QList<AutoGroupSuggestion> result;
    for (const QString &key : std::as_const(order)) {
        const QList<int> &indexes = members[key];
        if (indexes.size() < qMax(2, minimum)) continue;
        AutoGroupSuggestion suggestion;
        suggestion.category = topicOfKey.value(key);
        suggestion.name = suggestion.category.isEmpty() ? cleanLabel(key.mid(5), 30) : suggestion.category;
        suggestion.color = static_cast<int>(result.size()) % PaletteSize;
        suggestion.tabs = indexes;
        result.append(suggestion);
    }
    return result;
}

} // namespace dmu::tabs
