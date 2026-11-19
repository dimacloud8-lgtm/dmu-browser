#pragma once

#include <QString>
#include <QStringList>

namespace dmu::privacy {

enum class Grade { A, B, C, D, F };

struct SiteSignals {
    bool secure{true};
    int trackersBlocked{0};
    int adsBlocked{0};
    int thirdPartyHosts{0};
    int thirdPartyCookies{0};
    int fingerprintAttempts{0};
    int sensitivePermissions{0};
};

struct PrivacyScore {
    int value{100};
    Grade grade{Grade::A};
    QStringList reasons; // every deduction is listed
};

PrivacyScore computeScore(const SiteSignals &signalsOfSite);
QString gradeLetter(Grade grade);

} // namespace dmu::privacy
