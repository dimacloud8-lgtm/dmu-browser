#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

#include <optional>

namespace dmu::subtitles {

struct Cue {
    qint64 startMs{0};
    qint64 endMs{0};
    QString text;  // plain text with line breaks; only <i>, <b>, <u> survive (see cleanCueText)
};

constexpr int MaxCues = 20000;
constexpr int MaxCueChars = 2000;
constexpr qint64 MaxFileBytes = 4 * 1024 * 1024;

// Subtitle file → cues. SRT and WebVTT are recognised by content; the text may be UTF-8 (with or without BOM),
// UTF-16 with BOM, or Windows-1251 (common for Ukrainian/Russian .srt). nullopt when there are no valid cues.
std::optional<QList<Cue>> parseSubtitles(const QByteArray &data);

// Windows-1251 → text, independent of ICU/platform codecs.
QString decodeWindows1251(const QByteArray &data);

// Decoded text of a subtitle file (encoding detection as above).
QString decodeSubtitleText(const QByteArray &data);

// Safe cue text: ASS/SSA tags and unknown markup removed, &, < and > escaped, only <i>/<b>/<u> kept.
QString cleanCueText(const QString &text);

// WebVTT document for a <track>; `offsetMs` shifts every cue (negative = earlier), cues ending before 0 are dropped.
QString toWebVtt(const QList<Cue> &cues, qint64 offsetMs = 0);

// "00:01:02.345"
QString formatTimestamp(qint64 ms);

} // namespace dmu::subtitles
