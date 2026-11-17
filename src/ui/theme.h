#pragma once

#include "core/settings.h"

#include <QColor>
#include <QImage>
#include <QList>
#include <QPalette>
#include <QString>

namespace dmu::theme {

struct Preset {
    QString name;
    QColor color;
};

const QList<Preset> &presets();

// Call once right after QApplication is created: remembers the system colours.
void initialize();

// "system" follows the operating system; "light" / "dark" are forced.
bool effectiveDark(const QString &mode);
QPalette buildPalette(bool dark, const QColor &accent);

// Built-in start-page backgrounds (resources ":/backgrounds/<id>.jpg").
struct Background {
    QString id;
    QString name;
    bool light;  // light artwork: the start page uses dark text and a white veil
    bool animated{false};  // drawn by the start page (CSS), no full-size image
};
const QList<Background> &backgrounds();

// Ready-made combinations of mode + accent + background.
struct ThemePreset {
    QString name;
    QString mode;        // light | dark
    QColor accent;
    QString background;  // built-in id
};
const QList<ThemePreset> &themePresets();

QString backgroundResourcePath(const QString &id, bool thumbnail);
bool isLightBackground(const QString &id);
bool isAnimatedBackground(const QString &id);

// The image chosen in `settings` (built-in or custom); null when none.
QImage startBackgroundImage(const Settings &settings);

// "data:image/jpeg;base64,…" for the chosen start-page background (empty when none/unusable).
QString startBackgroundDataUrl(const Settings &settings);

// True when `settings` selects something that can be drawn behind the start page.
bool hasStartBackground(const Settings &settings);

// Dominant, reasonably saturated colour of an image (fallback: average colour).
QColor accentFromImage(const QImage &image);

// Accent actually used: the image colour when requested and available.
QColor effectiveAccent(const Settings &settings);

// Applies style, palette, accent and (Qt 6.8+) the colour scheme web pages see.
void apply(const Settings &settings);

// Copies `source` into `destination` as a JPEG that fits 1920x1200.
bool importBackground(const QString &source, const QString &destination, QString *error);

// "data:image/jpeg;base64,…" for the stored background (empty when unusable).
QString backgroundDataUrl(const QString &path);

} // namespace dmu::theme
