#pragma once

#include <QDialog>
#include <QPixmap>

class QLabel;

namespace dmu {

// Preview of a captured screenshot with copy / save actions.
class ScreenshotDialog final : public QDialog
{
    Q_OBJECT

public:
    ScreenshotDialog(const QPixmap &image, const QString &note, QWidget *parent = nullptr);

    static QString defaultFileName(const QDateTime &now);
    static QString defaultDirectory();
    // Saves as PNG or JPEG depending on the suffix; false on failure.
    static bool save(const QPixmap &image, const QString &path);

private:
    void copyToClipboard();
    void saveAs();

    QPixmap image_;
    QLabel *status_{};
};

} // namespace dmu
