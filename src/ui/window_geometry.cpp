#include "window_geometry.h"

#include <algorithm>

namespace dmu {

QRect initialWindowRect(const QRect &available, const QSize &preferred, const QSize &minimum)
{
    const int maxW = std::max(1, available.width() * 9 / 10);
    const int maxH = std::max(1, available.height() * 9 / 10);
    const auto fit = [](int preferred, int maximum, int minimum) {
        return std::max(std::min(preferred, maximum), std::min(minimum, maximum));
    };
    const QSize size(fit(preferred.width(), maxW, minimum.width()), fit(preferred.height(), maxH, minimum.height()));
    QRect rect(QPoint(0, 0), size);
    rect.moveCenter(available.center());
    return rect;
}

} // namespace dmu
