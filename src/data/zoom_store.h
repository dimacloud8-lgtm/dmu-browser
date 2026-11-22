#pragma once

#include <QHash>
#include <QString>

namespace dmu {

// Per-host zoom factors. An empty path keeps the store in memory only
// (private / Tor windows), so no browsing trace reaches the disk.
// Next page zoom for Ctrl+wheel and the keyboard: the usual browser steps (25 % … 500 %); direction > 0 zooms in.
// A value between two steps moves to the nearest step in that direction.
double steppedZoom(double current, int direction);

class ZoomStore final
{
public:
    static constexpr double MinimumZoom = 0.25;
    static constexpr double MaximumZoom = 5.0;
    static constexpr qsizetype Capacity = 2000;

    explicit ZoomStore(QString path);

    double zoomFor(const QString &host) const;  // 1.0 when unknown
    void setZoom(const QString &host, double factor);  // ~1.0 forgets the host
    void clear();
    qsizetype size() const { return zoom_.size(); }

private:
    void load();
    void save() const;

    QString path_;
    QHash<QString, double> zoom_;
};

} // namespace dmu
