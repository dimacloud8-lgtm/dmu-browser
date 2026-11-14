#include "url_utils.h"

#include <QHostAddress>
#include <QRegularExpression>
#include <QUrlQuery>
#include <algorithm>

namespace dmu::url {

namespace {
const QString PlaceholderToken = QStringLiteral("{query}");

bool hasExplicitScheme(const QString &value)
{
    static const QRegularExpression pattern(
        QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*://"));
    return pattern.match(value).hasMatch();
}

bool isHttpUrl(const QUrl &url)
{
    const QString scheme = url.scheme().toLower();
    return scheme == QLatin1String("http") || scheme == QLatin1String("https");
}

bool looksLikeHost(const QString &host)
{
    return host.contains(QLatin1Char('.')) || host == QLatin1String("localhost")
        || isIpAddress(host);
}
} // namespace

QString normalizeHost(const QString &value)
{
    QString host = value.trimmed().toLower();
    if (host.startsWith(QLatin1String("*."))) host.remove(0, 2);
    if (host.endsWith(QLatin1Char('.'))) host.chop(1);
    if (host.isEmpty()) return {};

    const QByteArray ace = QUrl::toAce(host);
    return ace.isEmpty() ? QString() : QString::fromLatin1(ace).toLower();
}

bool hostInSet(const QString &host, const QSet<QString> &set)
{
    QString candidate = host;
    while (!candidate.isEmpty()) {
        if (set.contains(candidate)) return true;
        const qsizetype dot = candidate.indexOf(QLatin1Char('.'));
        if (dot < 0) break;
        candidate.remove(0, dot + 1);
    }
    return false;
}

bool isIpAddress(const QString &host)
{
    QHostAddress address;
    return address.setAddress(host);
}

bool isLocalOrPrivateHost(const QString &host)
{
    if (host.isEmpty() || !host.contains(QLatin1Char('.'))) return true;
    if (host == QLatin1String("localhost") || isIpAddress(host)) return true;
    return host.endsWith(QLatin1String(".local"))
        || host.endsWith(QLatin1String(".localhost"))
        || host.endsWith(QLatin1String(".internal"))
        || host.endsWith(QLatin1String(".lan"))
        || host.endsWith(QLatin1String(".onion"));
}

bool isValidSearchTemplate(const QString &candidate)
{
    if (candidate.count(PlaceholderToken) != 1) return false;
    const QUrl url(QString(candidate).replace(PlaceholderToken,
                                              QStringLiteral("x")),
                   QUrl::StrictMode);
    return url.isValid() && url.scheme() == QLatin1String("https")
        && !url.host().isEmpty();
}

QUrl searchUrl(const QString &query, const QString &searchTemplate)
{
    const QString effective = isValidSearchTemplate(searchTemplate)
        ? searchTemplate : DefaultSearchTemplate;
    const QString encoded = QString::fromLatin1(
        QUrl::toPercentEncoding(query.trimmed()));
    return QUrl(QString(effective).replace(PlaceholderToken, encoded));
}

SecurityLevel securityLevel(const QUrl &url)
{
    if (isInternalUrl(url)) return SecurityLevel::Internal;
    if (url.scheme().toLower() == QLatin1String("https")) return SecurityLevel::Secure;
    return isLocalOrPrivateHost(url.host()) ? SecurityLevel::Local : SecurityLevel::NotSecure;
}

QString shortcutTemplate(const QString &keyword)
{
    struct Shortcut { const char *key; const char *templateUrl; };
    static constexpr Shortcut Shortcuts[] = {
        {"g", "https://www.google.com.ua/search?q={query}"},
        {"ddg", "https://duckduckgo.com/?q={query}"},
        {"bing", "https://www.bing.com/search?q={query}"},
        {"brave", "https://search.brave.com/search?q={query}"},
        {"yt", "https://www.youtube.com/results?search_query={query}"},
        {"wiki", "https://uk.wikipedia.org/w/index.php?search={query}"},
        {"maps", "https://www.google.com/maps/search/{query}"},
    };
    const QString key = keyword.toLower();
    for (const Shortcut &shortcut : Shortcuts) {
        if (key == QLatin1String(shortcut.key)) return QString::fromLatin1(shortcut.templateUrl);
    }
    return {};
}

QUrl fromUserInput(const QString &input, const QString &searchTemplate)
{
    const QString value = input.trimmed();
    if (value.isEmpty()) return {};

    // "yt: котики" searches with another engine for this one query.
    static const QRegularExpression shortcutPattern(
        QStringLiteral("^([A-Za-z]{1,6}):\\s*(\\S.*)$"));
    if (const auto match = shortcutPattern.match(value);
        match.hasMatch() && !match.captured(2).startsWith(QLatin1String("//"))) {
        if (const QString engine = shortcutTemplate(match.captured(1)); !engine.isEmpty()) {
            return searchUrl(match.captured(2), engine);
        }
    }

    const auto asSearch = [&] { return searchUrl(value, searchTemplate); };
    if (value.contains(QRegularExpression(QStringLiteral("\\s")))) {
        return asSearch();
    }

    if (hasExplicitScheme(value)) {
        const QUrl url(value, QUrl::StrictMode);
        return (url.isValid() && isHttpUrl(url) && !url.host().isEmpty())
            ? url : asSearch();
    }

    const QUrl guessed = QUrl::fromUserInput(value);
    if (guessed.isValid() && isHttpUrl(guessed)
        && looksLikeHost(guessed.host())) {
        return guessed;
    }
    return asSearch();
}

bool isMainFrameSchemeAllowed(const QUrl &url)
{
    static const QSet<QString> allowed{
        QStringLiteral("http"), QStringLiteral("https"),
        QStringLiteral("about"), QStringLiteral("blob"),
        QStringLiteral("chrome-error")};
    return allowed.contains(url.scheme().toLower());
}

bool isExternalScheme(const QUrl &url)
{
    const QString scheme = url.scheme().toLower();
    return scheme == QLatin1String("mailto") || scheme == QLatin1String("tel");
}

bool isInternalUrl(const QUrl &url)
{
    const QString scheme = url.scheme().toLower();
    return url.isEmpty() || scheme == QLatin1String("data")
        || scheme == QLatin1String("about");
}

QString displayText(const QUrl &url)
{
    if (isInternalUrl(url)) return {};
    const QString host = url.host();
    const bool ascii = std::all_of(host.cbegin(), host.cend(),
                                   [](QChar c) { return c.unicode() < 128; });
    return ascii ? url.toString() : QString::fromUtf8(url.toEncoded());
}

} // namespace dmu::url
