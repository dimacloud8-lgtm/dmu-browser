#pragma once

#include <QString>

namespace dmu::privacy {

// What a scanned QR payload is, and whether it may be opened. Dangerous schemes are never opened.
struct QrContent {
    enum class Kind { Link, Text, Unsafe };

    Kind kind{Kind::Text};
    QString text;
    QString host;    // Link: shown to the user before opening
    bool insecure{false}; // Link over plain http
    QString scheme;  // Unsafe

    static constexpr int MaxLength = 4096;
    static QrContent classify(const QString &raw);
};

} // namespace dmu::privacy
