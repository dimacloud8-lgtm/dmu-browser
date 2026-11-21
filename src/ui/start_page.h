#pragma once

#include <QList>
#include <QString>
#include <QUrl>

namespace dmu {

struct StartPageModel {
    QString searchTemplate;
    QString modeLabel;  // e.g. "Tor", "Приватний режим", empty for standard
    QList<QPair<QString, QUrl>> shortcuts;  // title, url
    // Appearance
    bool explicitScheme{false};   // false: follow prefers-color-scheme
    bool dark{false};             // used when explicitScheme is true
    QString accent;               // "#RRGGBB" or empty
    QString backgroundDataUrl;    // "data:image/{jpeg|png|gif|webp};base64,…" or empty
    bool backgroundLight{false};  // light artwork: dark text, white veil
    int backgroundDim{25};        // 0..80, % of the veil
    QString backgroundFit{QStringLiteral("cover")};  // cover | contain | stretch | center
    int backgroundZoom{100};      // 100..300 %
    int backgroundPosX{50};       // 0..100 % focal point
    int backgroundPosY{50};
    int backgroundBlur{0};        // 0..20 px
    QString animation;            // "anim_aurora" | "anim_stars" | "anim_grid" | "anim_waves" or empty
};

// Static, script-free page protected by a strict CSP. All dynamic values
// are HTML-escaped.
QString buildStartPageHtml(const StartPageModel &model);

} // namespace dmu
