#include "site_utils.h"

#include "core/url_utils.h"

#include <QSet>
#include <QStringList>

namespace dmu::privacy {

QString siteOf(const QString &rawHost)
{
    static const QSet<QString> secondLevel{"co", "com", "org", "net", "gov", "edu", "ac", "or", "ne", "go", "mil"};
    const QString host = url::normalizeHost(rawHost);
    if (host.isEmpty() || url::isIpAddress(host) || !host.contains('.')) return host;
    const QStringList labels = host.split('.');
    if (labels.size() <= 2) return host;
    const bool country = labels.last().size() == 2 && secondLevel.contains(labels.at(labels.size() - 2));
    return labels.mid(labels.size() - (country ? 3 : 2)).join('.');
}

bool isThirdParty(const QString &pageHost, const QString &requestHost)
{
    const QString page = siteOf(pageHost);
    const QString request = siteOf(requestHost);
    return !page.isEmpty() && !request.isEmpty() && page != request;
}

} // namespace dmu::privacy
