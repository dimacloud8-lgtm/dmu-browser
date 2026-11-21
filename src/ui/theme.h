#pragma once

#include "core/settings.h"

#include <QColor>
#include <QImage>
#include <QList>
#include <QPalette>
#include <QSize>
#include <QStringList>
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

// "data:image/<jpeg|png|gif|webp>;base64,…" for the stored background (empty when unusable or above 1.4 MB).
QString backgroundDataUrl(const QString &path);

// Image kind by content, not by file name: "image/jpeg" | "image/png" | "image/gif" | "image/webp" or empty.
QString imageMimeType(const QByteArray &bytes);
bool isAnimatedImageBytes(const QByteArray &bytes);
bool isAnimatedImageFile(const QString &path);

// Library of the user's own backgrounds (a folder inside the profile; files bg_<timestamp>.<ext>).
QStringList libraryImages(const QString &libraryDir);  // newest first
// Adds a picture: animated GIF/WebP/APNG are kept as they are (up to 1.4 MB); everything else becomes a JPEG that
// fits 1920x1200. `notice` (optional) receives a non-fatal remark, `error` the reason of a failure.
bool importToLibrary(const QString &source, const QString &libraryDir, QString *savedPath, QString *notice, QString *error);
bool removeFromLibrary(const QString &libraryDir, const QString &path);  // only files inside libraryDir
// Draws `source` into a `target` canvas exactly as the start page does: fit = cover | contain | stretch | center,
// zoom 100..300 %, focal point posX/posY 0..100 %. Used by the editor preview and to bake a crop into a file.
QImage renderBackground(const QImage &source, const QSize &target, const QString &fit, int zoom, int posX, int posY);

// Stores an edited (cropped/rotated) picture as a new library item.
bool saveEditedImage(const QImage &image, const QString &libraryDir, QString *savedPath);

} // namespace dmu::theme
