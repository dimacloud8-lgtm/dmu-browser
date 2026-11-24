#include "launch_options.h"

#include <QRegularExpression>

namespace dmu {

bool isValidProfileName(const QString &name)
{
    static const QRegularExpression pattern(
        QStringLiteral("^[A-Za-z0-9_-]{1,32}$"));
    return pattern.match(name).hasMatch();
}

bool isValidSocksEndpoint(const QString &endpoint)
{
    static const QRegularExpression pattern(QStringLiteral(
        "^(?:[A-Za-z0-9](?:[A-Za-z0-9.-]{0,251}[A-Za-z0-9])?"
        "|\\[[0-9A-Fa-f:]{2,39}\\]):(\\d{1,5})$"));
    const auto match = pattern.match(endpoint);
    if (!match.hasMatch()) return false;
    const int port = match.captured(1).toInt();
    return port > 0 && port <= 65535;
}

bool splitSocksEndpoint(const QString &endpoint, QString *host, quint16 *port)
{
    if (!isValidSocksEndpoint(endpoint)) return false;
    const qsizetype colon = endpoint.lastIndexOf(QLatin1Char(':'));
    QString parsedHost = endpoint.left(colon);
    if (parsedHost.startsWith(QLatin1Char('['))) {
        parsedHost = parsedHost.mid(1, parsedHost.size() - 2);
    }
    if (host) *host = parsedHost;
    if (port) *port = static_cast<quint16>(endpoint.mid(colon + 1).toUInt());
    return true;
}

bool isLoopbackHost(const QString &host)
{
    const QString value = host.toLower();
    return value == QLatin1String("localhost") || value == QLatin1String("127.0.0.1")
        || value == QLatin1String("::1");
}

LaunchOptions parseLaunchOptions(const QStringList &arguments)
{
    static const QString torSocksPrefix = QStringLiteral("--tor-socks=");
    static const QString profilePrefix = QStringLiteral("--profile=");
    static const QString appPrefix = QStringLiteral("--app=");

    LaunchOptions options;
    for (const QString &argument : arguments) {
        if (argument == QLatin1String("--tor")) {
            options.tor = true;
        } else if (argument == QLatin1String("--private")) {
            options.privateMode = true;
        } else if (argument.startsWith(torSocksPrefix)) {
            const QString value = argument.mid(torSocksPrefix.size());
            if (isValidSocksEndpoint(value)) {
                options.socksEndpoint = value;
            } else {
                options.warnings << QStringLiteral(
                    "Некоректний --tor-socks, використано 127.0.0.1:9050.");
            }
        } else if (argument.startsWith(profilePrefix)) {
            const QString value = argument.mid(profilePrefix.size());
            if (isValidProfileName(value)) {
                options.profile = value;
            } else {
                options.warnings << QStringLiteral(
                    "Некоректна назва профілю, використано \"default\".");
            }
        } else if (argument.startsWith(appPrefix)) {
            const QUrl url(argument.mid(appPrefix.size()), QUrl::StrictMode);
            const QString scheme = url.scheme().toLower();
            if (url.isValid() && !url.host().isEmpty() && (scheme == QLatin1String("http") || scheme == QLatin1String("https"))) {
                options.appUrl = url;
                options.urls.append(url);
            } else {
                options.warnings << QStringLiteral("Некоректна адреса --app, застосунок не запущено.");
            }
        } else if (!argument.startsWith(QLatin1String("-"))) {
            const QUrl url(argument, QUrl::StrictMode);
            const QString scheme = url.scheme().toLower();
            if (url.isValid() && !url.host().isEmpty()
                && (scheme == QLatin1String("http")
                    || scheme == QLatin1String("https"))) {
                options.urls.append(url);
            }
        }
    }
    return options;
}

QStringList buildChromiumFlags(const LaunchOptions &options)
{
    QStringList flags{
        QStringLiteral("--no-pings"),
        QStringLiteral("--disable-domain-reliability"),
        QStringLiteral("--disable-background-networking"),
    };

    if (options.tor) {
        flags << QStringLiteral("--proxy-server=socks5://%1")
                     .arg(options.socksEndpoint)
              // Every hostname must be resolved by the proxy, never locally.
              << QStringLiteral(
                     "--host-resolver-rules=MAP * ~NOTFOUND , EXCLUDE localhost")
              << QStringLiteral(
                     "--force-webrtc-ip-handling-policy=disable_non_proxied_udp")
              << QStringLiteral("--disable-quic")
              << QStringLiteral("--dns-prefetch-disable");
    }
    return flags;
}

} // namespace dmu
