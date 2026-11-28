#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>

#include <optional>

namespace dmu::video {

struct VideoEntry {
    QString url;       // normalized page address (see normalizeUrl)
    QString title;
    double position{0};  // seconds
    double duration{0};
    qint64 updatedMs{0};
    bool favorite{false};
    bool finished{false};
};

// History of watched videos, favourites and smart resuming of the playback position. Pure logic: the window feeds it
// samples of the main video of the page and asks where to continue.
class VideoLibrary
{
public:
    static constexpr int MaxEntries = 500;
    static constexpr double MinDuration = 60;        // shorter clips (ads, previews, GIFs) are not tracked
    static constexpr double MinResume = 15;          // watched less than this: start from the beginning
    static constexpr double FinishedTail = 30;       // within the last 30 s (or 95 %): the video counts as finished
    static constexpr double RewindOnResume = 3;      // continue a little earlier to regain the context

    // Page address as the identity of a video: http(s) only, no fragment, no tracking parameters, no credentials.
    static QString normalizeUrl(const QUrl &url);

    // Sample of the playback. Returns false for pages/clips that are not tracked.
    bool record(const QUrl &page, const QString &title, double position, double duration, qint64 nowMs);

    // Where to continue (seconds), if it makes sense: not finished, not at the very start.
    std::optional<double> resumePosition(const QUrl &page) const;

    bool isFavorite(const QUrl &page) const;
    // Adds or removes a favourite; returns the new state.
    bool toggleFavorite(const QUrl &page, const QString &title, qint64 nowMs);

    QList<VideoEntry> recent(int count) const;   // newest first, only entries that were watched
    QList<VideoEntry> favorites() const;         // newest first
    void clearHistory();                         // favourites stay, their positions are forgotten
    void remove(const QUrl &page);
    int count() const { return static_cast<int>(entries_.size()); }

    QByteArray toJson() const;
    bool loadJson(const QByteArray &data);

private:
    int indexOf(const QString &url) const;
    void trim();

    QList<VideoEntry> entries_;
};

QString formatPosition(double seconds);  // "5:07", "1:02:03"

} // namespace dmu::video
