#include "qr_content.h"

#include "core/url_utils.h"

#include <QRegularExpression>
#include <QSet>
#include <QUrl>

namespace dmu::privacy {

QrContent QrContent::classify(const QString &raw)
{
    static const QSet<QString> dangerous{"javascript", "data", "file", "intent", "content", "vbscript", "blob", "android-app"};
    static const QRegularExpression schemePattern(QStringLiteral("^([a-zA-Z][a-zA-Z0-9+.-]*):"));

    QrContent result;
    result.text = raw.trimmed().left(MaxLength);
    const auto match = schemePattern.match(result.text);
    const QString scheme = match.hasMatch() ? match.captured(1).toLower() : QString();
    if (dangerous.contains(scheme)) {
        result.kind = Kind::Unsafe;
        result.scheme = scheme;
        return result;
    }
    const QUrl parsed(result.text, QUrl::StrictMode);
    const bool http = parsed.isValid() && (scheme == QLatin1String("http") || scheme == QLatin1String("https"));
    bool spaces = false;
    for (const QChar c : result.text) spaces = spaces || c.isSpace();
    if (http && !parsed.host().isEmpty() && !spaces) {
        result.kind = Kind::Link;
        result.host = url::normalizeHost(parsed.host());
        result.insecure = scheme == QLatin1String("http");
    }
    return result;
}

} // namespace dmu::privacy
