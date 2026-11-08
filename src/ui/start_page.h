#pragma once

#include <QList>
#include <QString>
#include <QUrl>

namespace dmu {

struct StartPageModel {
    QString searchTemplate;
    QString modeLabel;  // e.g. "Tor", "Приватний режим", empty for standard
    QList<QPair<QString, QUrl>> shortcuts;  // title, url
};

// Static, script-free page protected by a strict CSP. All dynamic values
// are HTML-escaped.
QString buildStartPageHtml(const StartPageModel &model);

} // namespace dmu
