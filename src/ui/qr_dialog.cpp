#include "qr_dialog.h"

#include "privacy/qr_content.h"
#include "qr_codec.h"
#include "region_selector.h"

#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QGuiApplication>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

namespace dmu {

QrDialog::QrDialog(const QUrl &pageUrl, QWidget *parent) : QDialog(parent), pageUrl_(pageUrl)
{
    setWindowTitle(QStringLiteral("QR-код"));
    auto *layout = new QVBoxLayout(this);

    code_ = new QLabel(this);
    code_->setAlignment(Qt::AlignCenter);
    code_->setMinimumSize(300, 300);
    layout->addWidget(code_);

    const QImage image = pageUrl_.isEmpty() ? QImage() : renderQr(pageUrl_.toString(QUrl::FullyEncoded), 300);
    if (image.isNull()) {
        code_->setWordWrap(true);
        code_->setText(pageUrl_.isEmpty()
            ? QStringLiteral("Для приватних, Tor та службових сторінок QR не створюється.")
            : QStringLiteral("Адреса завелика для QR-коду."));
    } else {
        code_->setPixmap(QPixmap::fromImage(image));
        auto *address = new QLabel(pageUrl_.toDisplayString(QUrl::RemoveUserInfo), this);
        address->setWordWrap(true);
        address->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(address);
        auto *copy = new QPushButton(QStringLiteral("Копіювати посилання"), this);
        connect(copy, &QPushButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(pageUrl_.toString()); });
        layout->addWidget(copy);
    }

    auto *clipboard = new QPushButton(QStringLiteral("Сканувати з буфера обміну"), this);
    auto *file = new QPushButton(QStringLiteral("Сканувати з файлу…"), this);
    auto *screen = new QPushButton(QStringLiteral("Сканувати область екрана…"), this);
    for (QPushButton *button : {clipboard, file, screen}) layout->addWidget(button);
    connect(clipboard, &QPushButton::clicked, this, &QrDialog::scanClipboard);
    connect(file, &QPushButton::clicked, this, &QrDialog::scanFile);
    connect(screen, &QPushButton::clicked, this, &QrDialog::scanScreenRegion);
}

void QrDialog::scanClipboard()
{
    const QImage image = QGuiApplication::clipboard()->image();
    if (image.isNull()) {
        QMessageBox::information(this, windowTitle(), QStringLiteral("У буфері обміну немає зображення."));
        return;
    }
    scanImage(image);
}

void QrDialog::scanFile()
{
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Зображення з QR-кодом"), {},
                                                      QStringLiteral("Зображення (*.png *.jpg *.jpeg *.bmp *.gif *.webp)"));
    if (path.isEmpty()) return;
    QImage image;
    if (!image.load(path)) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Не вдалося відкрити зображення."));
        return;
    }
    scanImage(image);
}

void QrDialog::scanScreenRegion()
{
    QScreen *screen = windowHandle() ? windowHandle()->screen() : QGuiApplication::primaryScreen();
    if (!screen) return;
    hide(); // the dialog must not appear in the capture
    QTimer::singleShot(250, this, [this, screen] {
        const QPixmap shot = screen->grabWindow(0);
        RegionSelector selector(shot);
        selector.exec();
        const QPixmap region = selector.selection();
        show();
        if (!region.isNull()) scanImage(region.toImage());
    });
}

void QrDialog::scanImage(const QImage &image)
{
    const auto text = decodeQr(image);
    if (!text) {
        QMessageBox::information(this, windowTitle(), QStringLiteral("QR-код не знайдено. Спробуйте чіткіше або більше зображення."));
        return;
    }
    showResult(*text);
}

void QrDialog::showResult(const QString &raw)
{
    const privacy::QrContent content = privacy::QrContent::classify(raw);
    QMessageBox box(QMessageBox::Information, QStringLiteral("Результат сканування"), QString(), QMessageBox::NoButton, this);
    box.setTextInteractionFlags(Qt::TextSelectableByMouse);
    QPushButton *open = nullptr;
    QPushButton *search = nullptr;
    switch (content.kind) {
    case privacy::QrContent::Kind::Link:
        box.setText(QStringLiteral("Посилання на %1").arg(content.host.toHtmlEscaped()));
        box.setInformativeText(content.text + (content.insecure
            ? QStringLiteral("\n\nУвага: адреса без HTTPS, дані не захищені.") : QString()));
        open = box.addButton(QStringLiteral("Відкрити"), QMessageBox::AcceptRole);
        break;
    case privacy::QrContent::Kind::Text:
        box.setText(QStringLiteral("Текст"));
        box.setInformativeText(content.text);
        search = box.addButton(QStringLiteral("Шукати"), QMessageBox::AcceptRole);
        break;
    case privacy::QrContent::Kind::Unsafe:
        box.setIcon(QMessageBox::Warning);
        box.setText(QStringLiteral("Небезпечний вміст"));
        box.setInformativeText(QStringLiteral("Схема «%1:» не відкривається автоматично. Її можна лише скопіювати.\n\n%2")
                                   .arg(content.scheme, content.text));
        break;
    }
    QPushButton *copy = box.addButton(QStringLiteral("Копіювати"), QMessageBox::ActionRole);
    box.addButton(QStringLiteral("Закрити"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == copy) {
        QGuiApplication::clipboard()->setText(content.text);
    } else if (open && box.clickedButton() == open) {
        emit openRequested(QUrl(content.text));
        accept();
    } else if (search && box.clickedButton() == search) {
        emit searchRequested(content.text);
        accept();
    }
}

} // namespace dmu
