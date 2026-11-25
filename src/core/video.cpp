#include "video.h"

#include <QRegularExpression>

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

const QStringList &subtitleColorNames()
{
    static const QStringList names{QStringLiteral("white"), QStringLiteral("yellow"), QStringLiteral("cyan"), QStringLiteral("green")};
    return names;
}

QString subtitleColorHex(const QString &name)
{
    if (name == QLatin1String("yellow")) return QStringLiteral("#ffe44d");
    if (name == QLatin1String("cyan")) return QStringLiteral("#5ee6ff");
    if (name == QLatin1String("green")) return QStringLiteral("#7dff7d");
    return QStringLiteral("#ffffff");
}

bool isValidSubtitleLang(const QString &lang)
{
    static const QRegularExpression pattern(QStringLiteral("^[a-z]{2,3}(-[a-z]{2,4})?$"));
    return pattern.match(lang).hasMatch();
}

QString subtitleCall(const SubtitleStyle &style)
{
    const QString lang = isValidSubtitleLang(style.lang) ? style.lang : QStringLiteral("uk");
    return QStringLiteral("window.__dmuVideo && window.__dmuVideo.configureSubs(%1, \"%2\", %3, \"%4\", %5)")
        .arg(style.autoSelect ? QStringLiteral("true") : QStringLiteral("false"), lang)
        .arg(std::clamp(style.sizePercent, 50, 300))
        .arg(subtitleColorHex(style.color))
        .arg(std::clamp(style.backgroundPercent, 0, 100));
}

QString buildScript(QString source, int ratePercent, bool autoFullscreen, bool gestures, const SubtitleStyle &subtitles)
{
    source.replace(QStringLiteral("__SUBAUTO__"), subtitles.autoSelect ? QStringLiteral("true") : QStringLiteral("false"));
    source.replace(QStringLiteral("__SUBLANG__"), isValidSubtitleLang(subtitles.lang) ? subtitles.lang : QStringLiteral("uk"));
    source.replace(QStringLiteral("__SUBSIZE__"), QString::number(std::clamp(subtitles.sizePercent, 50, 300)));
    source.replace(QStringLiteral("__SUBCOLOR__"), subtitleColorHex(subtitles.color));
    source.replace(QStringLiteral("__SUBBG__"), QString::number(std::clamp(subtitles.backgroundPercent, 0, 100)));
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
