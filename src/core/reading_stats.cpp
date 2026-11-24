#include "reading_stats.h"

#include <QtMath>

#include <algorithm>

namespace dmu::reading {

ReadingStats statsFromCharacters(int characters, double speechSpeed)
{
    ReadingStats stats;
    if (characters <= 0) return stats;
    stats.words = std::max(1, qRound(characters / 6.2));
    stats.readMinutes = std::max(1, static_cast<int>(std::ceil(stats.words / 180.0)));
    const double speed = std::clamp(speechSpeed, 0.5, 3.0);
    stats.listenMinutes = std::max(1, static_cast<int>(std::ceil(stats.words / (140.0 * speed))));
    return stats;
}

QString formatMinutes(int minutes)
{
    minutes = std::max(0, minutes);
    if (minutes < 60) return QStringLiteral("%1 хв").arg(minutes);
    const int hours = minutes / 60, rest = minutes % 60;
    return rest == 0 ? QStringLiteral("%1 год").arg(hours) : QStringLiteral("%1 год %2 хв").arg(hours).arg(rest);
}

} // namespace dmu::reading
