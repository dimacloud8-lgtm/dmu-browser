#include "net/cookie_header.h"

#include <QDateTime>
#include <algorithm>

namespace dmu {

namespace {

bool domainMatches(const QString &host, const QNetworkCookie &cookie)
{
    QString domain = cookie.domain().toLower();
    if (domain.isEmpty())
        return false;
    // Chromium віддає доменні cookie з ведучою крапкою, host-only — без неї.
    const bool domainCookie = domain.startsWith(QLatin1Char('.'));
    if (domainCookie)
        domain.remove(0, 1);
    if (host == domain)
        return true;
    return domainCookie && host.endsWith(QLatin1Char('.') + domain);
}

bool pathMatches(const QString &requestPath, const QString &cookiePath)
{
    const QString req = requestPath.isEmpty() ? QStringLiteral("/") : requestPath;
    const QString path = cookiePath.isEmpty() ? QStringLiteral("/") : cookiePath;
    if (req == path)
        return true;
    if (!req.startsWith(path))
        return false;
    return path.endsWith(QLatin1Char('/')) || req.at(path.size()) == QLatin1Char('/');
}

} // namespace

QByteArray cookieHeaderFor(const QUrl &url, const QList<QNetworkCookie> &cookies, qint64 nowMs)
{
    const QString host = url.host().toLower();
    if (host.isEmpty())
        return {};
    const bool secure = url.scheme() == QLatin1String("https");

    QList<const QNetworkCookie *> matched;
    for (const QNetworkCookie &c : cookies) {
        if (c.name().isEmpty())
            continue;
        if (!c.isSessionCookie() && c.expirationDate().toMSecsSinceEpoch() <= nowMs)
            continue;
        if (c.isSecure() && !secure)
            continue;
        if (!domainMatches(host, c) || !pathMatches(url.path(), c.path()))
            continue;
        matched.append(&c);
    }
    // Довші шляхи першими (RFC 6265, 5.4).
    std::stable_sort(matched.begin(), matched.end(),
                     [](const QNetworkCookie *a, const QNetworkCookie *b) { return a->path().size() > b->path().size(); });

    QByteArray header;
    for (const QNetworkCookie *c : matched) {
        if (!header.isEmpty())
            header += "; ";
        header += c->name() + '=' + c->value();
    }
    return header;
}

} // namespace dmu
