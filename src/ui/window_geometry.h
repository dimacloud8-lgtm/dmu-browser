#pragma once

#include <QRect>
#include <QSize>

namespace dmu {

// Initial window rectangle: the preferred size, but never more than 90 % of the usable screen area (so that all
// edges stay reachable at any scaling), at least `minimum`, centred in `available`.
QRect initialWindowRect(const QRect &available, const QSize &preferred = QSize(1440, 900),
                        const QSize &minimum = QSize(640, 420));

} // namespace dmu
