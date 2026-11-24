#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace dmu {

struct LaunchOptions {
    bool tor{false};
    bool privateMode{false};
    QString socksEndpoint{QStringLiteral("127.0.0.1:9050")};
    QString profile{QStringLiteral("default")};
    QList<QUrl> urls;
    QUrl appUrl;  // --app=<url>: a site as an application (own window without tabs and toolbar)
    QStringList warnings;

    // Tor and private windows never persist anything to disk.
    bool isApp() const { return appUrl.isValid(); }
    bool isEphemeral() const { return tor || privateMode; }
};

bool isValidProfileName(const QString &name);
bool isValidSocksEndpoint(const QString &endpoint);

// Splits a validated "host:port" / "[v6]:port" endpoint. Returns false for
// malformed input.
bool splitSocksEndpoint(const QString &endpoint, QString *host, quint16 *port);
bool isLoopbackHost(const QString &host);

// `arguments` must not contain argv[0].
LaunchOptions parseLaunchOptions(const QStringList &arguments);

// Chromium switches derived from options. Each element is one argv token,
// so values may safely contain spaces.
QStringList buildChromiumFlags(const LaunchOptions &options);

} // namespace dmu
