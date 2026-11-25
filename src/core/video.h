#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// Smart Video Player (Windows): швидкість відтворення та сценарій для сторінок.
// Швидкість у відсотках, як і в Android-версії (Settings.videoRate).
namespace dmu::video {

constexpr int MinRate = 50;
constexpr int MaxRate = 300;

// Типові значення меню: 0.5×, 0.75×, 1×, 1.25×, 1.5×, 1.75×, 2×, 2.5×, 3×.
const QList<int> &ratePresets();

int clampRate(int percent);

// Наступне/попереднє значення з ряду (direction > 0 — швидше). Нетипове значення «прилипає» до найближчого в напрямку руху.
int stepRate(int current, int direction);

// «1×», «1.25×», «0.5×», «3×».
QString rateLabel(int percent);

// Subtitles: automatic choice of an embedded track by language and the look of the cues (::cue styling).
struct SubtitleStyle {
    bool autoSelect{true};
    QString lang{QStringLiteral("uk")};
    int sizePercent{100};                     // 50..300
    QString color{QStringLiteral("white")};   // white | yellow | cyan | green
    int backgroundPercent{60};                // 0..100, opacity of the black box behind the text
};
const QStringList &subtitleColorNames();
QString subtitleColorHex(const QString &name);   // "#ffffff" for unknown names
bool isValidSubtitleLang(const QString &lang);   // "uk", "en", "pt-br"
// JS expression that applies the style to an already loaded page (window.__dmuVideo.configureSubs).
QString subtitleCall(const SubtitleStyle &style);

// Підставляє параметри в шаблон `resources/js/video_player.js`.
QString buildScript(QString source, int ratePercent, bool autoFullscreen, bool gestures, const SubtitleStyle &subtitles = {});

// Результат `__dmuVideo.pip()` → повідомлення для користувача (порожньо — нічого показувати).
QString pipMessage(const QString &result);

} // namespace dmu::video
