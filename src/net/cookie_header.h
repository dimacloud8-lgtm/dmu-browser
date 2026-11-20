#pragma once

#include <QByteArray>
#include <QList>
#include <QNetworkCookie>
#include <QUrl>

namespace dmu {

// Формує заголовок Cookie для запиту на `url` із наявних cookie профілю (правила RFC 6265):
// збіг домену (host-only — лише точний хост), збіг шляху за межею сегмента, Secure — лише https,
// прострочені відкидаються. Порожній результат — cookie для цього URL немає.
QByteArray cookieHeaderFor(const QUrl &url, const QList<QNetworkCookie> &cookies, qint64 nowMs);

} // namespace dmu
