#pragma once

#include <QList>
#include <QString>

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

// Підставляє параметри в шаблон `resources/js/video_player.js`.
QString buildScript(QString source, int ratePercent, bool autoFullscreen, bool gestures);

// Результат `__dmuVideo.pip()` → повідомлення для користувача (порожньо — нічого показувати).
QString pipMessage(const QString &result);

} // namespace dmu::video
