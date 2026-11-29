#include "subtitles.h"

#include <QRegularExpression>
#include <QStringDecoder>

#include <algorithm>
#include <array>

namespace dmu::subtitles {

namespace {

bool isValidUtf8(const QByteArray &data)
{
    QStringDecoder decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    const QString text = decoder(data);
    return !decoder.hasError();
}

// "1:02:03,456" / "02:03.4" → milliseconds, -1 when invalid
qint64 parseTimestamp(const QString &text)
{
    static const QRegularExpression pattern(QStringLiteral("^(?:(\\d{1,3}):)?(\\d{1,2}):(\\d{2})[.,](\\d{1,3})$"));
    const auto m = pattern.match(text.trimmed());
    if (!m.hasMatch()) return -1;
    const qint64 hours = m.captured(1).toLongLong(), minutes = m.captured(2).toLongLong(), seconds = m.captured(3).toLongLong();
    QString fraction = m.captured(4);
    while (fraction.size() < 3) fraction += QLatin1Char('0');
    if (minutes > 59 || seconds > 59) return -1;
    return ((hours * 60 + minutes) * 60 + seconds) * 1000 + fraction.toLongLong();
}

// 0x80–0xBF of Windows-1251; 0xC0–0xFF map linearly to U+0410–U+044F.
// Own table: Qt on Windows has no named legacy codecs without ICU, so QStringDecoder("Windows-1251") is invalid there.
constexpr std::array<char16_t, 64> Cp1251High = {
    0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
    0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0xFFFD, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
    0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
    0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457};

} // namespace

QString decodeWindows1251(const QByteArray &data)
{
    QString out;
    out.reserve(data.size());
    for (const char raw : data) {
        const auto byte = static_cast<unsigned char>(raw);
        if (byte < 0x80) out += QChar(byte);
        else if (byte < 0xC0) out += QChar(Cp1251High[byte - 0x80]);
        else out += QChar(static_cast<char16_t>(0x0410 + (byte - 0xC0)));
    }
    return out;
}

QString decodeSubtitleText(const QByteArray &data)
{
    if (data.startsWith("\xEF\xBB\xBF")) return QString::fromUtf8(data.mid(3));
    if (data.startsWith("\xFF\xFE")) return QString::fromUtf16(reinterpret_cast<const char16_t *>(data.constData() + 2), (data.size() - 2) / 2);
    if (data.startsWith("\xFE\xFF")) {
        QByteArray swapped = data.mid(2);
        for (qsizetype i = 0; i + 1 < swapped.size(); i += 2) std::swap(swapped[i], swapped[i + 1]);
        return QString::fromUtf16(reinterpret_cast<const char16_t *>(swapped.constData()), swapped.size() / 2);
    }
    if (isValidUtf8(data)) return QString::fromUtf8(data);
    return decodeWindows1251(data);
}

QString cleanCueText(const QString &input)
{
    QString text = input;
    static const QRegularExpression assTags(QStringLiteral("\\{\\\\[^}]*\\}"));
    text.remove(assTags);
    static const QRegularExpression tag(QStringLiteral("<(/?)([a-zA-Z][a-zA-Z0-9.]*)[^>]*>"));
    QString out;
    qsizetype pos = 0;
    auto it = tag.globalMatch(text);
    const auto escape = [](QString s) {
        s.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
        s.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
        s.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
        return s;
    };
    while (it.hasNext()) {
        const auto m = it.next();
        out += escape(text.mid(pos, m.capturedStart() - pos));
        const QString name = m.captured(2).toLower();
        if (name == QLatin1String("i") || name == QLatin1String("b") || name == QLatin1String("u")) {
            out += QStringLiteral("<%1%2>").arg(m.captured(1), name);  // attributes are dropped
        }
        pos = m.capturedEnd();
    }
    out += escape(text.mid(pos));
    // blank lines and the cue-ending sequence would end the cue in WebVTT
    out.replace(QRegularExpression(QStringLiteral("\\n{2,}")), QStringLiteral("\n"));
    out.replace(QStringLiteral("-->"), QStringLiteral("--&gt;"));
    return out.trimmed().left(MaxCueChars);
}

std::optional<QList<Cue>> parseSubtitles(const QByteArray &data)
{
    if (data.isEmpty() || data.size() > MaxFileBytes) return std::nullopt;
    QString text = decodeSubtitleText(data);
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    static const QRegularExpression arrow(QStringLiteral("^\\s*((?:\\d{1,3}:)?\\d{1,2}:\\d{2}[.,]\\d{1,3})\\s*-->\\s*((?:\\d{1,3}:)?\\d{1,2}:\\d{2}[.,]\\d{1,3})"));
    QList<Cue> cues;
    for (const QString &block : text.split(QRegularExpression(QStringLiteral("\\n\\s*\\n")), Qt::SkipEmptyParts)) {
        if (cues.size() >= MaxCues) break;
        const QStringList lines = block.split(QLatin1Char('\n'));
        int timing = -1;
        for (int i = 0; i < lines.size() && i < 3; ++i) {  // an index or an identifier may come first
            if (arrow.match(lines.at(i)).hasMatch()) { timing = i; break; }
        }
        if (timing < 0) continue;  // WEBVTT header, NOTE, STYLE, REGION or garbage
        const auto m = arrow.match(lines.at(timing));
        const qint64 start = parseTimestamp(m.captured(1)), end = parseTimestamp(m.captured(2));
        if (start < 0 || end <= start) continue;
        const QString body = cleanCueText(lines.mid(timing + 1).join(QLatin1Char('\n')));
        if (body.isEmpty()) continue;
        cues.append({start, end, body});
    }
    if (cues.isEmpty()) return std::nullopt;
    std::stable_sort(cues.begin(), cues.end(), [](const Cue &a, const Cue &b) { return a.startMs < b.startMs; });
    return cues;
}

QString formatTimestamp(qint64 ms)
{
    ms = std::max<qint64>(0, ms);
    return QStringLiteral("%1:%2:%3.%4")
        .arg(ms / 3600000, 2, 10, QLatin1Char('0')).arg(ms / 60000 % 60, 2, 10, QLatin1Char('0'))
        .arg(ms / 1000 % 60, 2, 10, QLatin1Char('0')).arg(ms % 1000, 3, 10, QLatin1Char('0'));
}

QString toWebVtt(const QList<Cue> &cues, qint64 offsetMs)
{
    QString out = QStringLiteral("WEBVTT\n\n");
    for (const Cue &cue : cues) {
        const qint64 end = cue.endMs + offsetMs;
        if (end <= 0) continue;
        out += formatTimestamp(cue.startMs + offsetMs) + QStringLiteral(" --> ") + formatTimestamp(end) + QLatin1Char('\n')
            + cue.text + QStringLiteral("\n\n");
    }
    return out;
}

} // namespace dmu::subtitles
