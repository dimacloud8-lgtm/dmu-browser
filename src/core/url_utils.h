#pragma once

#include <QSet>
#include <QString>
#include <QUrl>

namespace dmu::url {

inline const QString DefaultSearchTemplate =
    QStringLiteral("https://www.google.com.ua/search?q={query}");

// Lower-case ACE (Punycode) form without "*." prefix / trailing dot.
// Returns an empty string for unusable input.
QString normalizeHost(const QString &value);

// True when `host` or any parent domain is in `set` (set holds ACE names).
bool hostInSet(const QString &host, const QSet<QString> &set);

bool isIpAddress(const QString &host);

// Hosts that must never be force-upgraded to HTTPS (local/intranet names).
bool isLocalOrPrivateHost(const QString &host);

enum class SecurityLevel { Internal, Secure, Local, NotSecure };
// https -> Secure; http to localhost/private networks -> Local; other http -> NotSecure.
SecurityLevel securityLevel(const QUrl &url);

bool isValidSearchTemplate(const QString &candidate);
QUrl searchUrl(const QString &query, const QString &searchTemplate);

// Address-bar engine shortcuts: "g: текст", "ddg: ...", "yt: ...", "wiki: ...".
// Returns the template for a keyword or an empty string when unknown.
QString shortcutTemplate(const QString &keyword);

// Converts address-bar text into a navigable http(s) URL or a search URL.
QUrl fromUserInput(const QString &input, const QString &searchTemplate);

bool isMainFrameSchemeAllowed(const QUrl &url);
bool isExternalScheme(const QUrl &url);
bool isInternalUrl(const QUrl &url);

// Text for the address bar; IDN hosts are shown as Punycode (anti-homograph).
QString displayText(const QUrl &url);

} // namespace dmu::url
