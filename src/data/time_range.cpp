#include "time_range.h"

#include <QLocale>
#include <QTimeZone>

namespace dmu {

TimeRange rangeFor(HistoryPreset preset, const QDateTime &now)
{
    const QDate today = now.date();
    const auto startOf = [&](const QDate &day) { return day.startOfDay(now.timeZone()); };
    switch (preset) {
    case HistoryPreset::LastHour: return {now.addSecs(-3600), {}};
    case HistoryPreset::Last24Hours: return {now.addDays(-1), {}};
    case HistoryPreset::Today: return {startOf(today), {}};
    case HistoryPreset::Yesterday: return {startOf(today.addDays(-1)), startOf(today)};
    case HistoryPreset::Last7Days: return {now.addDays(-7), {}};
    case HistoryPreset::Last30Days: return {now.addDays(-30), {}};
    case HistoryPreset::ThisMonth: return {startOf(QDate(today.year(), today.month(), 1)), {}};
    case HistoryPreset::AllTime: return {};
    }
    return {};
}

QString presetLabel(HistoryPreset preset)
{
    switch (preset) {
    case HistoryPreset::LastHour: return QStringLiteral("Остання година");
    case HistoryPreset::Last24Hours: return QStringLiteral("Останні 24 години");
    case HistoryPreset::Today: return QStringLiteral("Сьогодні");
    case HistoryPreset::Yesterday: return QStringLiteral("Вчора");
    case HistoryPreset::Last7Days: return QStringLiteral("Останні 7 днів");
    case HistoryPreset::Last30Days: return QStringLiteral("Останні 30 днів");
    case HistoryPreset::ThisMonth: return QStringLiteral("Цього місяця");
    case HistoryPreset::AllTime: return QStringLiteral("Увесь період");
    }
    return {};
}

QString dayHeading(const QDate &day, const QDate &today)
{
    const QLocale ukrainian(QLocale::Ukrainian);
    if (day == today) {
        return QStringLiteral("Сьогодні — ") + ukrainian.toString(day, QStringLiteral("d MMMM yyyy"));
    }
    if (day == today.addDays(-1)) {
        return QStringLiteral("Вчора — ") + ukrainian.toString(day, QStringLiteral("d MMMM yyyy"));
    }
    return ukrainian.toString(day, QStringLiteral("dddd, d MMMM yyyy"));
}

} // namespace dmu
