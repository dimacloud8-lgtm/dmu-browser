#pragma once

#include <QDialog>
#include <QUrl>

class QLabel;

namespace dmu {

// QR tools: code of the current page, and scanning from the clipboard, an image file or a screen region.
// Links are never opened automatically; dangerous schemes can only be copied.
class QrDialog final : public QDialog
{
    Q_OBJECT

public:
    // `pageUrl` is empty for private / internal pages: nothing is encoded then.
    QrDialog(const QUrl &pageUrl, QWidget *parent = nullptr);

signals:
    void openRequested(const QUrl &url);
    void searchRequested(const QString &text);

private:
    void scanImage(const QImage &image);
    void scanClipboard();
    void scanFile();
    void scanScreenRegion();
    void showResult(const QString &raw);

    QUrl pageUrl_;
    QLabel *code_{};
};

} // namespace dmu
