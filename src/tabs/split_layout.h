#pragma once

#include <algorithm>
#include <QtGlobal>
#include <optional>

namespace dmu::tabs {

enum class SplitOrientation { SideBySide, TopBottom };

// Split-view state: two tabs shown together, side by side or one above the other.
struct SplitLayout {
    static constexpr double MinRatio = 0.2;
    static constexpr double MaxRatio = 0.8;

    SplitOrientation orientation{SplitOrientation::SideBySide};
    double ratio{0.5};
    qint64 primaryId{-1};
    qint64 secondaryId{-1};

    bool active() const { return primaryId >= 0 && secondaryId >= 0 && primaryId != secondaryId; }

    SplitLayout opened(qint64 primary, qint64 secondary) const
    {
        SplitLayout next = *this;
        if (primary == secondary || primary < 0 || secondary < 0) {
            next.primaryId = next.secondaryId = -1;
        } else {
            next.primaryId = primary;
            next.secondaryId = secondary;
        }
        return next;
    }
    SplitLayout withRatio(double value) const
    {
        SplitLayout next = *this;
        next.ratio = std::clamp(value, MinRatio, MaxRatio);
        return next;
    }
    SplitLayout toggledOrientation() const
    {
        SplitLayout next = *this;
        next.orientation = orientation == SplitOrientation::SideBySide ? SplitOrientation::TopBottom : SplitOrientation::SideBySide;
        return next;
    }
    // The divider keeps its screen position, so the ratio mirrors.
    SplitLayout swapped() const
    {
        SplitLayout next = *this;
        std::swap(next.primaryId, next.secondaryId);
        next.ratio = std::clamp(1.0 - ratio, MinRatio, MaxRatio);
        return next;
    }
    // The split ends when either pane closes; the surviving tab stays open on its own.
    SplitLayout afterClosed(qint64 id) const
    {
        SplitLayout next = *this;
        if (id == primaryId || id == secondaryId)
            next.primaryId = next.secondaryId = -1;
        return next;
    }
    std::optional<qint64> otherOf(qint64 id) const
    {
        if (!active())
            return std::nullopt;
        if (id == primaryId)
            return secondaryId;
        if (id == secondaryId)
            return primaryId;
        return std::nullopt;
    }
};

} // namespace dmu::tabs
