#include "zoom_store.h"

#include "core/json_io.h"
#include "core/url_utils.h"

#include <QJsonObject>
#include <algorithm>
#include <cmath>

namespace dmu {

ZoomStore::ZoomStore(QString path) : path_(std::move(path)) { load(); }

double ZoomStore::zoomFor(const QString &host) const
{
    return zoom_.value(url::normalizeHost(host), 1.0);
}

void ZoomStore::setZoom(const QString &host, double factor)
{
    const QString key = url::normalizeHost(host);
    if (key.isEmpty()) return;

    const double clamped = std::clamp(factor, MinimumZoom, MaximumZoom);
    if (std::abs(clamped - 1.0) < 0.005) {
        if (zoom_.remove(key) == 0) return;
    } else {
        if (!zoom_.contains(key) && zoom_.size() >= Capacity) return;
        zoom_.insert(key, clamped);
    }
    save();
}

void ZoomStore::clear()
{
    if (zoom_.isEmpty()) return;
    zoom_.clear();
    save();
}

void ZoomStore::load()
{
    if (path_.isEmpty()) return;
    const auto document = readJsonFile(path_);
    if (!document || !document->isObject()) return;

    const QJsonObject object = document->object();
    for (auto it = object.begin(); it != object.end() && zoom_.size() < Capacity; ++it) {
        const QString key = url::normalizeHost(it.key());
        if (key.isEmpty() || !it.value().isDouble()) continue;
        const double factor = std::clamp(it.value().toDouble(), MinimumZoom, MaximumZoom);
        if (std::abs(factor - 1.0) >= 0.005) zoom_.insert(key, factor);
    }
}

void ZoomStore::save() const
{
    if (path_.isEmpty()) return;
    QJsonObject object;
    for (auto it = zoom_.cbegin(); it != zoom_.cend(); ++it) object.insert(it.key(), it.value());
    writeJsonAtomic(path_, QJsonDocument(object));
}

} // namespace dmu
