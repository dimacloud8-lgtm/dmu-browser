#include "qr_codec.h"

#include <BarcodeFormat.h>
#include <BitMatrix.h>
#include <CharacterSet.h>
#include <MultiFormatWriter.h>
#include <ReadBarcode.h>

#include <algorithm>
#include <exception>

namespace dmu {

std::optional<QString> decodeQr(const QImage &source)
{
    if (source.isNull()) return std::nullopt;
    // Big screenshots are scaled down: QR modules stay readable and decoding stays fast.
    QImage image = source;
    constexpr int MaxSide = 2000;
    if (std::max(image.width(), image.height()) > MaxSide) {
        image = image.scaled(MaxSide, MaxSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    image = image.convertToFormat(QImage::Format_Grayscale8);
    try {
        ZXing::ReaderOptions options;
        options.setFormats(ZXing::BarcodeFormat::QRCode);
        options.setTryHarder(true);
        options.setTryRotate(true);
        const ZXing::ImageView view(image.constBits(), image.width(), image.height(), ZXing::ImageFormat::Lum,
                                    static_cast<int>(image.bytesPerLine()));
        const ZXing::Result result = ZXing::ReadBarcode(view, options);
        if (!result.isValid()) return std::nullopt;
        return QString::fromUtf8(result.text().c_str());
    } catch (const std::exception &) {
        return std::nullopt;
    }
}

QImage renderQr(const QString &text, int pixels)
{
    if (text.isEmpty()) return {};
    try {
        const ZXing::BitMatrix matrix = ZXing::MultiFormatWriter(ZXing::BarcodeFormat::QRCode)
                                            .setEncoding(ZXing::CharacterSet::UTF8)
                                            .setMargin(2)
                                            .setEccLevel(2)
                                            .encode(text.toUtf8().toStdString(), 0, 0);
        const int modules = std::max(matrix.width(), matrix.height());
        if (modules <= 0) return {};
        const int scale = std::max(1, pixels / modules);
        QImage image(matrix.width() * scale, matrix.height() * scale, QImage::Format_RGB32);
        image.fill(Qt::white);
        for (int y = 0; y < matrix.height(); ++y) {
            for (int x = 0; x < matrix.width(); ++x) {
                if (!matrix.get(x, y)) continue;
                for (int dy = 0; dy < scale; ++dy) {
                    QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y * scale + dy));
                    for (int dx = 0; dx < scale; ++dx) line[x * scale + dx] = qRgb(0, 0, 0);
                }
            }
        }
        return image;
    } catch (const std::exception &) {
        return {};
    }
}

} // namespace dmu
