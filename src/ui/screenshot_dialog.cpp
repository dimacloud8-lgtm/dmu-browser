#include "screenshot_dialog.h"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

namespace dmu {

ScreenshotDialog::ScreenshotDialog(const QPixmap &image, const QString &note, QWidget *parent)
    : QDialog(parent), image_(image)
{
    setWindowTitle(QStringLiteral("Знімок екрана"));
    resize(860, 600);
    auto *layout = new QVBoxLayout(this);

    auto *preview = new QLabel;
    const QPixmap shown = image.deviceIndependentSize().width() > 820
        ? image.scaledToWidth(820, Qt::SmoothTransformation) : image;
    preview->setPixmap(shown);
    auto *scroll = new QScrollArea;
    scroll->setWidget(preview);
    scroll->setAlignment(Qt::AlignCenter);
    layout->addWidget(scroll, 1);

    status_ = new QLabel(note.isEmpty()
        ? QStringLiteral("%1 × %2 пікселів").arg(image.width()).arg(image.height())
        : QStringLiteral("%1 × %2 пікселів · %3").arg(image.width()).arg(image.height()).arg(note));
    layout->addWidget(status_);

    auto *buttons = new QHBoxLayout;
    auto *copy = new QPushButton(QStringLiteral("Копіювати"));
    auto *save = new QPushButton(QStringLiteral("Зберегти…"));
    auto *close = new QPushButton(QStringLiteral("Закрити"));
    buttons->addWidget(copy);
    buttons->addWidget(save);
    buttons->addStretch(1);
    buttons->addWidget(close);
    layout->addLayout(buttons);

    connect(copy, &QPushButton::clicked, this, &ScreenshotDialog::copyToClipboard);
    connect(save, &QPushButton::clicked, this, &ScreenshotDialog::saveAs);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
}

QString ScreenshotDialog::defaultFileName(const QDateTime &now)
{
    return QStringLiteral("DMU-%1.png").arg(now.toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss")));
}

QString ScreenshotDialog::defaultDirectory()
{
    QString directory = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (directory.isEmpty()) directory = QDir::homePath();
    return QDir(directory).filePath(QStringLiteral("DMU"));
}

bool ScreenshotDialog::save(const QPixmap &image, const QString &path)
{
    if (image.isNull() || path.isEmpty()) return false;
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    const QString suffix = QFileInfo(path).suffix().toLower();
    const bool jpeg = suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg");
    return image.save(path, jpeg ? "JPEG" : "PNG", jpeg ? 92 : -1);
}

void ScreenshotDialog::copyToClipboard()
{
    QGuiApplication::clipboard()->setPixmap(image_);
    status_->setText(QStringLiteral("Скопійовано в буфер обміну."));
}

void ScreenshotDialog::saveAs()
{
    QDir().mkpath(defaultDirectory());
    const QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Зберегти знімок"),
        QDir(defaultDirectory()).filePath(defaultFileName(QDateTime::currentDateTime())),
        QStringLiteral("PNG (*.png);;JPEG (*.jpg *.jpeg)"));
    if (path.isEmpty()) return;
    if (save(image_, path)) {
        status_->setText(QStringLiteral("Збережено: %1").arg(QDir::toNativeSeparators(path)));
    } else {
        status_->setText(QStringLiteral("Не вдалося зберегти файл."));
    }
}

} // namespace dmu
