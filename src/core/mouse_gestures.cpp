#include "mouse_gestures.h"

#include <QList>
#include <QPair>

#include <cstdlib>

namespace dmu::mousegesture {

namespace {

// Dominant axis decides the direction; nullopt-like (QChar()) when both deltas are below the threshold.
QChar directionOf(const QPoint &delta)
{
    const int ax = std::abs(delta.x()), ay = std::abs(delta.y());
    if (ax < MinSegmentPx && ay < MinSegmentPx) return QChar();
    if (ax >= ay) return delta.x() < 0 ? QLatin1Char('L') : QLatin1Char('R');
    return delta.y() < 0 ? QLatin1Char('U') : QLatin1Char('D');
}

const QList<QPair<Action, QPair<const char *, const char *>>> &table()
{
    static const QList<QPair<Action, QPair<const char *, const char *>>> items = {
        {Action::Back, {"back", "Назад"}},
        {Action::Forward, {"forward", "Вперед"}},
        {Action::Reload, {"reload", "Оновити сторінку"}},
        {Action::NewTab, {"newTab", "Нова вкладка"}},
        {Action::CloseTab, {"closeTab", "Закрити вкладку"}},
        {Action::ReopenTab, {"reopenTab", "Відновити закриту вкладку"}},
        {Action::NextTab, {"nextTab", "Наступна вкладка"}},
        {Action::PreviousTab, {"previousTab", "Попередня вкладка"}},
        {Action::Home, {"home", "Домашня сторінка"}},
        {Action::ScrollTop, {"scrollTop", "На початок сторінки"}},
        {Action::ScrollBottom, {"scrollBottom", "У кінець сторінки"}},
    };
    return items;
}

} // namespace

void StrokeTracker::begin(const QPoint &start)
{
    active_ = true;
    overflow_ = false;
    anchor_ = start;
    path_.clear();
}

void StrokeTracker::move(const QPoint &position)
{
    if (!active_) return;
    const QChar dir = directionOf(position - anchor_);
    if (dir.isNull()) return;
    anchor_ = position;
    if (path_.isEmpty() || path_.back() != dir) {
        if (path_.size() >= MaxStrokes) overflow_ = true;
        else path_.append(dir);
    }
}

QString StrokeTracker::finish()
{
    const QString result = (active_ && !overflow_) ? path_ : QString();
    cancel();
    return result;
}

void StrokeTracker::cancel()
{
    active_ = false;
    overflow_ = false;
    path_.clear();
}

const QMap<QString, Action> &defaultBindings()
{
    static const QMap<QString, Action> bindings = {
        {QStringLiteral("L"), Action::Back},          {QStringLiteral("R"), Action::Forward},
        {QStringLiteral("U"), Action::Reload},        {QStringLiteral("D"), Action::NewTab},
        {QStringLiteral("DR"), Action::CloseTab},     {QStringLiteral("DL"), Action::ReopenTab},
        {QStringLiteral("UL"), Action::PreviousTab},  {QStringLiteral("UR"), Action::NextTab},
        {QStringLiteral("LU"), Action::ScrollTop},    {QStringLiteral("LD"), Action::ScrollBottom},
        {QStringLiteral("RU"), Action::Home},
    };
    return bindings;
}

Action actionFor(const QString &path) { return defaultBindings().value(path, Action::None); }

QString actionId(Action action)
{
    for (const auto &item : table()) if (item.first == action) return QString::fromLatin1(item.second.first);
    return {};
}

Action actionFromId(const QString &id)
{
    for (const auto &item : table()) if (id == QLatin1String(item.second.first)) return item.first;
    return Action::None;
}

QString actionTitle(Action action)
{
    for (const auto &item : table()) if (item.first == action) return QString::fromUtf8(item.second.second);
    return {};
}

} // namespace dmu::mousegesture
