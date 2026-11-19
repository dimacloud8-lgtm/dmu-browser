#pragma once

#include <QString>

namespace dmu::privacy {

// Registrable-domain heuristics without a public-suffix list (covers "co.uk" / "com.ua" shapes).
// "a.b.example.co.uk" -> "example.co.uk"; IP addresses and single labels are returned as is.
QString siteOf(const QString &rawHost);

bool isThirdParty(const QString &pageHost, const QString &requestHost);

} // namespace dmu::privacy
