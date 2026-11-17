#pragma once

#include <QString>

#ifndef DMU_VERSION
#define DMU_VERSION "0.0.0"
#endif

namespace dmu {

inline QString appVersion() { return QStringLiteral(DMU_VERSION); }
inline QString appName() { return QStringLiteral("DMU Browser"); }
inline QString authorName() { return QStringLiteral("Мартинів Д."); }
inline QString authorStudio() { return QStringLiteral("DMM_Studio Pro"); }
inline QString authorPlace() { return QStringLiteral("Україна, Львів"); }
inline QString copyrightYear() { return QStringLiteral("2026"); }

// "Мартинів Д. · Україна, Львів · 2026 · DMM_Studio Pro"
inline QString authorLine()
{
    return authorName() + QStringLiteral(" · ") + authorPlace() + QStringLiteral(" · ")
        + copyrightYear() + QStringLiteral(" · ") + authorStudio();
}

inline QString copyrightLine()
{
    return QStringLiteral("© ") + copyrightYear() + QLatin1Char(' ') + authorName()
        + QStringLiteral(", ") + authorStudio() + QStringLiteral(", ") + authorPlace();
}

} // namespace dmu
