#pragma once

#include <QDateTime>
#include <QString>

namespace dmu {

// Half-open interval [from, to). A null bound means "unbounded".
struct TimeRange {
    QDateTime from;
    QDateTime to;

    bool contains(const QDateTime &time) const
    {
        return (from.isNull() || time >= from) && (to.isNull() || time < to);
    }
    bool isUnbounded() const { return from.isNull() && to.isNull(); }
};

enum class HistoryPreset {
    LastHour,
    Last24Hours,
    Today,
    Yesterday,
    Last7Days,
    Last30Days,
    ThisMonth,
    AllTime,
};

TimeRange rangeFor(HistoryPreset preset, const QDateTime &now);
QString presetLabel(HistoryPreset preset);

// "Сьогодні — 11 листопада 2026", "Вчора — …", otherwise "середа, 5 листопада 2026".
QString dayHeading(const QDate &day, const QDate &today);

} // namespace dmu
