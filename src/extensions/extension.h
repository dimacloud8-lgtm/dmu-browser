#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace dmu {

// Subset of the Chrome content-script model: scripts and styles injected into
// http(s) pages that match a pattern. No chrome.* APIs, no background pages.
struct ContentScript {
    QStringList matches;
    QStringList excludeMatches;
    QStringList js;
    QStringList css;
    QString runAt{QStringLiteral("document_idle")};
    bool allFrames{false};
};

struct Extension {
    QString id;
    QString name;
    QString version;
    QString description;
    QString directory;  // absolute path of the installed copy
    QList<ContentScript> scripts;
    QStringList warnings;
    bool enabled{true};

    QStringList allMatches() const;
};

// One ready-to-inject script for QWebEngineScript.
struct InjectableScript {
    QString name;
    QString source;
    QString runAt;
    bool allFrames{false};
};

namespace extensions {

constexpr int MaximumManifestBytes = 256 * 1024;
constexpr qint64 MaximumScriptBytes = 2 * 1024 * 1024;
constexpr qint64 MaximumTotalBytes = 20 * 1024 * 1024;
constexpr int MaximumFiles = 500;

// "https://*.example.com/a/*" -> anchored regular expression (identical in PCRE
// and JavaScript); empty string when the pattern is invalid or not http(s).
QString matchPatternToRegex(const QString &pattern);

QString slugify(const QString &name);

// Parses manifest.json. On failure returns nullopt and fills `error`.
std::optional<Extension> parseManifest(const QByteArray &json, QString *error);

// Converts a Tampermonkey-style ".user.js" into an extension description plus the
// manifest.json to store next to the script. Greasemonkey GM_* APIs are not provided.
struct UserScript {
    Extension extension;
    QByteArray manifestJson;
};
std::optional<UserScript> parseUserScript(const QString &source, const QString &fileName,
                                          QString *error);

// Reads the script and style files of `extension` (paths must stay inside its
// directory) and builds the injectable scripts. Problems go to `warnings`.
QList<InjectableScript> buildScripts(const Extension &extension, QStringList *warnings);

} // namespace extensions
} // namespace dmu
