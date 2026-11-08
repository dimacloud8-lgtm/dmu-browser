#pragma once

#include "policy.h"

#include <QString>
#include <QStringList>

namespace dmu {

struct Settings {
    QString homepage;  // empty => built-in start page
    QString searchEngine{QStringLiteral("https://duckduckgo.com/?q={query}")};
    bool httpsOnly{true};
    QStringList httpsExceptions;  // hosts that may stay on plain HTTP
    bool sendGpc{true};           // Sec-GPC + DNT
    bool blockTrackers{true};
    bool blockThirdPartyCookies{true};
    bool restoreSession{true};
    bool askDownloadLocation{false};
    bool clearDataOnExit{false};
    bool webglEnabled{true};
};

Settings loadSettings(const QString &path);
bool saveSettings(const QString &path, const Settings &settings);

// Policy values always win over user values.
Settings applyPolicy(Settings settings, const Policy &policy);

// Edited settings minus policy-controlled fields (restored from `user`), so
// policy values are never written into the user's own settings file.
Settings withoutPolicyFields(Settings edited, const Settings &user,
                             const Policy &policy);

} // namespace dmu
