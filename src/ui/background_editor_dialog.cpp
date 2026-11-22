#include "background_editor_dialog.h"

#include "background_preview.h"
#include "theme.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QGuiApplication>
#include <QScreen>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QMovie>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTransform>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <functional>
#include <memory>

namespace dmu {

BackgroundEditorDialog::BackgroundEditorDialog(const Settings &current, QString libraryDir, QWidget *parent)
    : QDialog(parent), settings_(current), libraryDir_(std::move(libraryDir))
{
    setWindowTitle(QStringLiteral("Редактор фону"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setWindowFlag(Qt::WindowMinMaxButtonsHint, true);
    setSizeGripEnabled(true);
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(6);

    preview_ = new BackgroundPreview(this);
    layout->addWidget(preview_, 1);

    auto *form = new QFormLayout;
    fit_ = new QComboBox(this);
    fit_->addItem(QStringLiteral("Заповнити екран (обрізати зайве)"), QStringLiteral("cover"));
    fit_->addItem(QStringLiteral("Вмістити повністю"), QStringLiteral("contain"));
    fit_->addItem(QStringLiteral("Розтягнути"), QStringLiteral("stretch"));
    fit_->addItem(QStringLiteral("Оригінальний розмір по центру"), QStringLiteral("center"));
    form->addRow(QStringLiteral("Підгонка:"), fit_);

    const auto slider = [this](int low, int high) {
        auto *s = new QSlider(Qt::Horizontal, this);
        s->setRange(low, high);
        return s;
    };
    zoom_ = slider(100, 300);
    zoomLabel_ = new QLabel(this);
    posX_ = slider(0, 100);
    posY_ = slider(0, 100);
    blur_ = slider(0, 20);
    blurLabel_ = new QLabel(this);
    form->addRow(zoomLabel_, zoom_);
    form->addRow(QStringLiteral("Зсув по горизонталі:"), posX_);
    form->addRow(QStringLiteral("Зсув по вертикалі:"), posY_);
    form->addRow(blurLabel_, blur_);
    layout->addLayout(form);

    auto *tools = new QHBoxLayout;
    rotateLeft_ = new QPushButton(QStringLiteral("⟲ Повернути"), this);
    rotateRight_ = new QPushButton(QStringLiteral("Повернути ⟳"), this);
    bake_ = new QPushButton(QStringLiteral("Зберегти видиму частину як нове"), this);
    auto *resetButton = new QPushButton(QStringLiteral("Скинути"), this);
    for (auto *button : {rotateLeft_, rotateRight_, bake_, resetButton}) tools->addWidget(button);
    tools->addStretch(1);
    layout->addLayout(tools);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    connect(fit_, &QComboBox::currentIndexChanged, this, [this] {
        settings_.backgroundFit = fit_->currentData().toString();
        syncControls();
    });
    connect(zoom_, &QSlider::valueChanged, this, [this](int v) { settings_.backgroundZoom = v; syncControls(); });
    connect(posX_, &QSlider::valueChanged, this, [this](int v) { settings_.backgroundPosX = v; syncControls(); });
    connect(posY_, &QSlider::valueChanged, this, [this](int v) { settings_.backgroundPosY = v; syncControls(); });
    connect(blur_, &QSlider::valueChanged, this, [this](int v) { settings_.backgroundBlur = v; syncControls(); });
    connect(resetButton, &QPushButton::clicked, this, &BackgroundEditorDialog::reset);
    connect(rotateLeft_, &QPushButton::clicked, this, [this] { rotate(-90); });
    connect(rotateRight_, &QPushButton::clicked, this, [this] { rotate(90); });
    connect(bake_, &QPushButton::clicked, this, &BackgroundEditorDialog::bakeCrop);
    preview_->onPan = [this](int x, int y) { settings_.backgroundPosX = x; settings_.backgroundPosY = y; syncControls(); };
    preview_->onZoom = [this](int z) { settings_.backgroundZoom = z; syncControls(); };

    loadSource();
    syncControls();
    const QRect area = (parent ? parent->screen() : QGuiApplication::primaryScreen())->availableGeometry();
    resize(std::min(640, area.width() * 85 / 100), std::min(640, area.height() * 85 / 100));
}

void BackgroundEditorDialog::loadSource()
{
    animated_ = false;
    const bool custom = settings_.startBackground == QLatin1String("custom");
    const QString path = custom ? settings_.backgroundImage : theme::backgroundResourcePath(settings_.startBackground, false);
    still_ = theme::startBackgroundImage(settings_);
    if (custom && !path.isEmpty() && theme::isAnimatedImageFile(path)) {
        animated_ = true;
        preview_->setAnimation(path);
    } else {
        preview_->setStill(still_);
    }
    // Editing a stored file only makes sense for the user's own still pictures.
    const bool editable = custom && !animated_ && !still_.isNull();
    rotateLeft_->setEnabled(editable);
    rotateRight_->setEnabled(editable);
    bake_->setEnabled(editable);
    bake_->setToolTip(animated_ ? QStringLiteral("Недоступно для анімованих зображень") : QString());
}

void BackgroundEditorDialog::syncControls()
{
    {
        const QSignalBlocker a(fit_), b(zoom_), c(posX_), d(posY_), e(blur_);
        fit_->setCurrentIndex(std::max(0, fit_->findData(settings_.backgroundFit)));
        zoom_->setValue(settings_.backgroundZoom);
        posX_->setValue(settings_.backgroundPosX);
        posY_->setValue(settings_.backgroundPosY);
        blur_->setValue(settings_.backgroundBlur);
    }
    zoomLabel_->setText(QStringLiteral("Масштаб: %1 %").arg(settings_.backgroundZoom));
    blurLabel_->setText(QStringLiteral("Розмиття: %1 px").arg(settings_.backgroundBlur));
    preview_->setParams(settings_.backgroundFit, settings_.backgroundZoom, settings_.backgroundPosX,
                        settings_.backgroundPosY, settings_.backgroundDim);
}

void BackgroundEditorDialog::reset()
{
    const Settings defaults;
    settings_.backgroundFit = defaults.backgroundFit;
    settings_.backgroundZoom = defaults.backgroundZoom;
    settings_.backgroundPosX = defaults.backgroundPosX;
    settings_.backgroundPosY = defaults.backgroundPosY;
    settings_.backgroundBlur = defaults.backgroundBlur;
    syncControls();
}

// Rotates the stored still picture (a new library item replaces the old one).
void BackgroundEditorDialog::rotate(int degrees)
{
    if (still_.isNull()) return;
    QImage image = still_.transformed(QTransform().rotate(degrees), Qt::SmoothTransformation);
    QString saved;
    if (!theme::saveEditedImage(image, libraryDir_, &saved)) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Не вдалося зберегти зображення"));
        return;
    }
    // the old file stays: cancelling the dialog must not leave the settings pointing at a deleted picture
    settings_.backgroundImage = saved;
    loadSource();
    syncControls();
}

// What the preview shows becomes a new picture: the crop is baked in and the fitting is reset.
void BackgroundEditorDialog::bakeCrop()
{
    if (still_.isNull()) return;
    const QImage cropped = theme::renderBackground(still_, QSize(1600, 1000), settings_.backgroundFit,
                                                   settings_.backgroundZoom, settings_.backgroundPosX,
                                                   settings_.backgroundPosY);
    QString saved;
    if (!theme::saveEditedImage(cropped, libraryDir_, &saved)) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Не вдалося зберегти зображення"));
        return;
    }
    settings_.backgroundImage = saved;  // the original stays in the library
    reset();
    loadSource();
    syncControls();
}

} // namespace dmu
