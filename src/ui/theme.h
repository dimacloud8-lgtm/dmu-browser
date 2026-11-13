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
