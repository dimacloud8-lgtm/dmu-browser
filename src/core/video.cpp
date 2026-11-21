#include "video.h"

#include <QLocale>
#include <algorithm>

namespace dmu::video {

const QList<int> &ratePresets()
{
    static const QList<int> presets{50, 75, 100, 125, 150, 175, 200, 250, 300};
    return presets;
}

int clampRate(int percent) { return std::clamp(percent, MinRate, MaxRate); }

int stepRate(int current, int direction)
{
    const int value = clampRate(current);
    const QList<int> &presets = ratePresets();
    if (direction > 0) {
        for (int p : presets) {
            if (p > value) return p;
        }
        return presets.last();
    }
    if (direction < 0) {
        for (int i = presets.size() - 1; i >= 0; --i) {
            if (presets.at(i) < value) return presets.at(i);
        }
        return presets.first();
    }
    return value;
}

QString rateLabel(int percent)
{
    const double rate = clampRate(percent) / 100.0;
    // Без зайвих нулів і без локалізованого роздільника: «1.25×».
    return QLocale::c().toString(rate, 'g', 3) + QStringLiteral("×");
}

QString buildScript(QString source, int ratePercent, bool autoFullscreen, bool gestures)
{
    source.replace(QStringLiteral("__AUTO__"), autoFullscreen ? QStringLiteral("true") : QStringLiteral("false"));
    source.replace(QStringLiteral("__GESTURES__"), gestures ? QStringLiteral("true") : QStringLiteral("false"));
    source.replace(QStringLiteral("__RATE__"), QString::number(clampRate(ratePercent) / 100.0, 'f', 2));
    return source;
}

QString pipMessage(const QString &result)
{
    if (result == QLatin1String("ok")) return QStringLiteral("Відео відкрито поверх інших вікон");
    if (result == QLatin1String("closed")) return QStringLiteral("Режим «поверх вікон» вимкнено");
    if (result == QLatin1String("unsupported")) return QStringLiteral("Ця збірка Qt WebEngine не підтримує режим «поверх вікон»");
    if (result == QLatin1String("none")) return QStringLiteral("На сторінці немає відео, яке можна винести в окреме вікно");
    return {};
}

} // namespace dmu::video
