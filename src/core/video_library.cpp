#include "video_library.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>

#include <algorithm>
#include <cmath>

namespace dmu::video {

namespace {
bool isTrackingParameter(const QString &name)
{
    const QString n = name.toLower();
    return n.startsWith(QLatin1String("utm_")) || n == QLatin1String("fbclid") || n == QLatin1String("gclid")
        || n == QLatin1String("mc_cid") || n == QLatin1String("mc_eid") || n == QLatin1String("igshid")
        || n == QLatin1String("si") || n == QLatin1String("feature") || n == QLatin1String("t") || n == QLatin1String("start");
}
} // namespace

QString VideoLibrary::normalizeUrl(const QUrl &input)
{
    const QString scheme = input.scheme().toLower();
    if ((scheme != QLatin1String("http") && scheme != QLatin1String("https")) || input.host().isEmpty()) return {};
    QUrl url = input;
    url.setFragment({});
    url.setUserInfo({});
    QUrlQuery query(url);
    QList<QPair<QString, QString>> kept;
    for (const auto &item : query.queryItems(QUrl::FullyDecoded)) {
        if (!isTrackingParameter(item.first)) kept.append(item);
    }
    std::sort(kept.begin(), kept.end());  // parameter order does not change the page
    QUrlQuery clean;
    for (const auto &item : kept) clean.addQueryItem(item.first, item.second);
    url.setQuery(clean);
    return QString::fromLatin1(url.toEncoded(QUrl::FullyEncoded));
}

int VideoLibrary::indexOf(const QString &url) const
{
    for (int i = 0; i < entries_.size(); ++i) {
        if (entries_.at(i).url == url) return i;
    }
    return -1;
}

void VideoLibrary::trim()
{
    while (entries_.size() > MaxEntries) {
        int oldest = -1;
        for (int i = 0; i < entries_.size(); ++i) {
            if (!entries_.at(i).favorite && (oldest < 0 || entries_.at(i).updatedMs < entries_.at(oldest).updatedMs)) oldest = i;
        }
        if (oldest < 0) break;  // only favourites left: they are never dropped
        entries_.removeAt(oldest);
    }
}

bool VideoLibrary::record(const QUrl &page, const QString &title, double position, double duration, qint64 nowMs)
{
    const QString url = normalizeUrl(page);
    if (url.isEmpty() || !std::isfinite(position) || !std::isfinite(duration) || duration < MinDuration || position < 0) return false;
    position = std::min(position, duration);
    int i = indexOf(url);
    if (i < 0) {
        entries_.prepend({url, {}, 0, 0, 0, false, false});
        i = 0;
    }
    VideoEntry &entry = entries_[i];
    if (!title.trimmed().isEmpty()) entry.title = title.simplified().left(200);
    entry.duration = duration;
    entry.finished = position >= duration - FinishedTail || position >= duration * 0.95;
    entry.position = entry.finished ? 0 : position;
    entry.updatedMs = nowMs;
    trim();
    return true;
}

std::optional<double> VideoLibrary::resumePosition(const QUrl &page) const
{
    const int i = indexOf(normalizeUrl(page));
    if (i < 0) return std::nullopt;
    const VideoEntry &entry = entries_.at(i);
    if (entry.finished || entry.position < MinResume || entry.duration < MinDuration) return std::nullopt;
    return std::max(0.0, entry.position - RewindOnResume);
}

bool VideoLibrary::isFavorite(const QUrl &page) const
{
    const int i = indexOf(normalizeUrl(page));
    return i >= 0 && entries_.at(i).favorite;
}

bool VideoLibrary::toggleFavorite(const QUrl &page, const QString &title, qint64 nowMs)
{
    const QString url = normalizeUrl(page);
    if (url.isEmpty()) return false;
    int i = indexOf(url);
    if (i < 0) {
        entries_.prepend({url, title.simplified().left(200), 0, 0, nowMs, false, false});
        i = 0;
    }
    VideoEntry &entry = entries_[i];
    entry.favorite = !entry.favorite;
    if (entry.favorite && !title.trimmed().isEmpty()) entry.title = title.simplified().left(200);
    entry.updatedMs = std::max(entry.updatedMs, nowMs);
    const bool now = entry.favorite;
    if (!now && entry.position == 0 && entry.duration == 0) entries_.removeAt(i);  // nothing else known about it
    trim();
    return now;
}

QList<VideoEntry> VideoLibrary::recent(int count) const
{
    QList<VideoEntry> watched;
    for (const VideoEntry &e : entries_) {
        if (e.duration > 0) watched.append(e);
    }
    std::sort(watched.begin(), watched.end(), [](const VideoEntry &a, const VideoEntry &b) { return a.updatedMs > b.updatedMs; });
    return watched.mid(0, std::max(0, count));
}

QList<VideoEntry> VideoLibrary::favorites() const
{
    QList<VideoEntry> list;
    for (const VideoEntry &e : entries_) {
        if (e.favorite) list.append(e);
    }
    std::sort(list.begin(), list.end(), [](const VideoEntry &a, const VideoEntry &b) { return a.updatedMs > b.updatedMs; });
    return list;
}

void VideoLibrary::clearHistory()
{
    QList<VideoEntry> kept;
    for (VideoEntry e : std::as_const(entries_)) {
        if (!e.favorite) continue;
        e.position = 0;
        e.duration = 0;
        e.finished = false;
        kept.append(e);
    }
    entries_ = kept;
}

void VideoLibrary::remove(const QUrl &page)
{
    const int i = indexOf(normalizeUrl(page));
    if (i >= 0) entries_.removeAt(i);
}

QByteArray VideoLibrary::toJson() const
{
    QJsonArray array;
    for (const VideoEntry &e : entries_) {
        array.append(QJsonObject{{"url", e.url}, {"title", e.title}, {"pos", e.position}, {"dur", e.duration},
                                 {"at", e.updatedMs}, {"fav", e.favorite}, {"done", e.finished}});
    }
    return QJsonDocument(QJsonObject{{"v", 1}, {"entries", array}}).toJson(QJsonDocument::Compact);
}

bool VideoLibrary::loadJson(const QByteArray &data)
{
    const QJsonDocument document = QJsonDocument::fromJson(data);
    if (!document.isObject() || document.object().value("v").toInt() != 1) return false;
    QList<VideoEntry> loaded;
    for (const QJsonValue &value : document.object().value("entries").toArray()) {
        if (loaded.size() >= MaxEntries) break;
        const QJsonObject o = value.toObject();
        const QString url = normalizeUrl(QUrl(o.value("url").toString(), QUrl::StrictMode));
        if (url.isEmpty() || url != o.value("url").toString()) continue;  // only addresses this class could have written
        VideoEntry e;
        e.url = url;
        e.title = o.value("title").toString().simplified().left(200);
        e.duration = std::max(0.0, o.value("dur").toDouble());
        e.position = std::clamp(o.value("pos").toDouble(), 0.0, e.duration);
        e.updatedMs = static_cast<qint64>(o.value("at").toDouble());
        e.favorite = o.value("fav").toBool();
        e.finished = o.value("done").toBool();
        loaded.append(e);
    }
    entries_ = loaded;
    return true;
}

QString formatPosition(double seconds)
{
    const qint64 total = static_cast<qint64>(std::max(0.0, seconds));
    const qint64 h = total / 3600, m = total / 60 % 60, s = total % 60;
    return h > 0 ? QStringLiteral("%1:%2:%3").arg(h).arg(m, 2, 10, QLatin1Char('0')).arg(s, 2, 10, QLatin1Char('0'))
                 : QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QLatin1Char('0'));
}

} // namespace dmu::video
