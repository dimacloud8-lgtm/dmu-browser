#pragma once

#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <optional>

namespace dmu {

// Enterprise policy. Optional values override (and lock) user settings;
// boolean `allow*` flags default to permissive.
struct Policy {
    std::optional<QString> homepage;
    std::optional<QString> searchEngine;
    std::optional<bool> httpsOnly;
    std::optional<bool> clearDataOnExit;

    bool allowTor{true};
    bool allowPrivateWindow{true};
    bool allowDevTools{true};
    bool allowPasswordVault{true};
    bool allowDownloads{true};
    bool allowExtensions{true};
    bool allowFilterImport{true};
    bool allowHistory{true};

    QSet<QString> blockedDomains;    // ACE names, suffix-matched
    QSet<QString> allowOnlyDomains;  // when non-empty: main-frame allow-list

    bool isRestrictedNavigation() const { return !allowOnlyDomains.isEmpty(); }
};

struct PolicyLoadResult {
    Policy policy;
    bool fileFound{false};
    QString error;  // non-empty => file present but invalid (fail closed)
};

QString defaultPolicyPath();
std::optional<Policy> parsePolicy(const QByteArray &json, QString *error);
PolicyLoadResult loadPolicy(const QString &path);

// Main-frame navigation decision (blocked list + optional allow-list).
bool isNavigationAllowed(const Policy &policy, const QUrl &url);

} // namespace dmu
