#include "privacy_score.h"

#include <algorithm>

namespace dmu::privacy {

PrivacyScore computeScore(const SiteSignals &s)
{
    int score = 100;
    QStringList reasons;
    const auto deduct = [&](int points, const QString &reason) {
        if (points <= 0) return;
        score -= points;
        reasons.append(QStringLiteral("−%1: %2").arg(points).arg(reason));
    };
    if (!s.secure) deduct(30, QStringLiteral("з'єднання без HTTPS"));
    deduct(std::min(25, s.thirdPartyHosts * 2), QStringLiteral("сторонні домени на сторінці: %1").arg(s.thirdPartyHosts));
    const int blocked = s.trackersBlocked + s.adsBlocked;
    deduct(std::min(10, blocked / 2), QStringLiteral("спроби трекінгу та реклами (заблоковано): %1").arg(blocked));
    deduct(std::min(20, s.thirdPartyCookies * 4), QStringLiteral("сторонні cookie: %1").arg(s.thirdPartyCookies));
    deduct(std::min(10, s.fingerprintAttempts * 3), QStringLiteral("спроби fingerprinting: %1").arg(s.fingerprintAttempts));
    deduct(std::min(10, s.sensitivePermissions * 5), QStringLiteral("дозволи камери, мікрофона чи геолокації: %1").arg(s.sensitivePermissions));

    PrivacyScore result;
    result.value = std::clamp(score, 0, 100);
    result.grade = result.value >= 90 ? Grade::A : result.value >= 75 ? Grade::B : result.value >= 60 ? Grade::C
                 : result.value >= 40 ? Grade::D : Grade::F;
    result.reasons = reasons;
    return result;
}

QString gradeLetter(Grade grade)
{
    switch (grade) {
    case Grade::A: return QStringLiteral("A");
    case Grade::B: return QStringLiteral("B");
    case Grade::C: return QStringLiteral("C");
    case Grade::D: return QStringLiteral("D");
    case Grade::F: return QStringLiteral("F");
    }
    return QStringLiteral("F");
}

} // namespace dmu::privacy
