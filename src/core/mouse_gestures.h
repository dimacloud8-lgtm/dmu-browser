#pragma once

#include <QMap>
#include <QPoint>
#include <QString>

namespace dmu::mousegesture {

// Right button held + drag. A stroke path is a string of directions: "L", "R", "U", "D", e.g. "DR".
enum class Action { None, Back, Forward, Reload, NewTab, CloseTab, ReopenTab, NextTab, PreviousTab, Home, ScrollTop, ScrollBottom };

constexpr int MinSegmentPx = 30;   // movement shorter than this is jitter, not a stroke
constexpr int MaxStrokes = 4;      // longer paths are ignored (accidental scribbles)

// Collects pointer positions of one drag and reduces them to a direction path.
class StrokeTracker
{
public:
    void begin(const QPoint &start);
    void move(const QPoint &position);
    QString finish();              // path; tracker is reset
    void cancel();
    bool active() const { return active_; }
    QString path() const { return path_; }

private:
    bool active_{false};
    bool overflow_{false};
    QPoint anchor_;
    QString path_;
};

// Default bindings (Opera-style): L back, R forward, D new tab, DR close tab, U reload, UL/UR tab switching, …
const QMap<QString, Action> &defaultBindings();
Action actionFor(const QString &path);
QString actionId(Action action);                  // stable name for settings
Action actionFromId(const QString &id);           // None for unknown ids
QString actionTitle(Action action);               // Ukrainian label

} // namespace dmu::mousegesture
