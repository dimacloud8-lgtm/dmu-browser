#pragma once

#include <QImage>
#include <QString>
#include <optional>

namespace dmu {

// QR decoding / encoding on top of zxing-cpp.
std::optional<QString> decodeQr(const QImage &image);
// Black-on-white QR with a quiet zone, scaled by an integer factor to roughly `pixels` pixels.
// Null image when the text does not fit into a QR code.
QImage renderQr(const QString &text, int pixels);

} // namespace dmu
