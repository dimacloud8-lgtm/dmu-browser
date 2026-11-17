#include "appearance_dialog.h"

#include "theme.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QRadioButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace dmu {

AppearanceDialog::AppearanceDialog(const Settings &current, QString backgroundDestination,
                                   std::function<void(const Settings &)> preview, QWidget *parent)
    : QDialog(parent), settings_(current), original_(current),
      destination_(std::move(backgroundDestination)), preview_(std::move(preview))
{
    setWindowTitle(QStringLiteral("Оформлення"));
    auto *layout = new QVBoxLayout(this);

    // --- overall appearance
    auto *modeBox = new QGroupBox(QStringLiteral("Загальний вигляд"), this);
    auto *modeLayout = new QHBoxLayout(modeBox);
    system_ = new QRadioButton(QStringLiteral("Системний"), modeBox);
    light_ = new QRadioButton(QStringLiteral("Світлий"), modeBox);
    dark_ = new QRadioButton(QStringLiteral("Темний"), modeBox);
    for (auto *radio : {system_, light_, dark_}) modeLayout->addWidget(radio);
    modeLayout->addStretch(1);
    (settings_.themeMode == QLatin1String("dark") ? dark_
        : settings_.themeMode == QLatin1String("light") ? light_ : system_)->setChecked(true);
    layout->addWidget(modeBox);

    // --- colour theme
    auto *colorBox = new QGroupBox(QStringLiteral("Колірна тема"), this);
    auto *colorLayout = new QGridLayout(colorBox);
    swatches_ = new QButtonGroup(this);
    int column = 0;
    for (const theme::Preset &preset : theme::presets()) {
        auto *button = new QToolButton(colorBox);
        button->setCheckable(true);
        button->setFixedSize(36, 36);
        button->setToolTip(preset.name);
        button->setProperty("color", preset.color.name());
        button->setStyleSheet(QStringLiteral(
            "QToolButton{background:%1;border:2px solid transparent;border-radius:18px}"
            "QToolButton:checked{border:3px solid palette(text)}").arg(preset.color.name()));
        swatches_->addButton(button);
        colorLayout->addWidget(button, 0, column++);
        connect(button, &QToolButton::clicked, this, [this, color = preset.color] { setAccent(color); });
    }
    auto *custom = new QPushButton(QStringLiteral("Інший колір…"), colorBox);
    colorLayout->addWidget(custom, 0, column++);
    swatches_->setExclusive(true);
    fromImage_ = new QCheckBox(QStringLiteral("Підібрати колір за зображенням"), colorBox);
    colorLayout->addWidget(fromImage_, 1, 0, 1, column);
    layout->addWidget(colorBox);

    // --- image theme
    auto *imageBox = new QGroupBox(QStringLiteral("Тема зображення"), this);
    auto *imageLayout = new QVBoxLayout(imageBox);
    imageLabel_ = new QLabel(imageBox);
    imageLabel_->setMinimumHeight(110);
    imageLabel_->setAlignment(Qt::AlignCenter);
    imageLabel_->setFrameShape(QFrame::StyledPanel);
    auto *imageButtons = new QHBoxLayout;
    auto *choose = new QPushButton(QStringLiteral("Вибрати зображення…"), imageBox);
    auto *remove = new QPushButton(QStringLiteral("Прибрати"), imageBox);
    imageButtons->addWidget(choose);
    imageButtons->addWidget(remove);
    imageButtons->addStretch(1);
    auto *hint = new QLabel(QStringLiteral("Зображення показується на стартовій сторінці."), imageBox);
    hint->setStyleSheet(QStringLiteral("opacity:0.7"));
    imageLayout->addWidget(imageLabel_);
    imageLayout->addLayout(imageButtons);
    imageLayout->addWidget(hint);
    layout->addWidget(imageBox);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(this, &QDialog::rejected, this, [this] { if (preview_) preview_(original_); });

    for (auto *radio : {system_, light_, dark_}) {
        connect(radio, &QRadioButton::toggled, this, [this](bool on) {
            if (!on) return;
            settings_.themeMode = dark_->isChecked() ? QStringLiteral("dark")
                : light_->isChecked() ? QStringLiteral("light") : QStringLiteral("system");
            emitPreview();
        });
    }
    connect(custom, &QPushButton::clicked, this, [this] {
        const QColor chosen = QColorDialog::getColor(QColor(settings_.accentColor), this,
                                                     QStringLiteral("Колір теми"));
        if (chosen.isValid()) setAccent(chosen);
    });
    connect(fromImage_, &QCheckBox::toggled, this, [this](bool on) {
        settings_.accentFromImage = on && !settings_.backgroundImage.isEmpty();
        emitPreview();
    });
    connect(choose, &QPushButton::clicked, this, &AppearanceDialog::chooseImage);
    connect(remove, &QPushButton::clicked, this, &AppearanceDialog::removeImage);

    // select the swatch matching the current accent, if any
    for (QAbstractButton *button : swatches_->buttons()) {
        if (button->property("color").toString().compare(settings_.accentColor, Qt::CaseInsensitive) == 0) {
            button->setChecked(true);
        }
    }
    refreshPreview();
}

void AppearanceDialog::setAccent(const QColor &color)
{
    settings_.accentColor = color.name();
    settings_.accentFromImage = false;
    fromImage_->setChecked(false);
    // a custom colour leaves every swatch unchecked
    swatches_->setExclusive(false);
    for (QAbstractButton *button : swatches_->buttons()) {
        button->setChecked(button->property("color").toString().compare(color.name(), Qt::CaseInsensitive) == 0);
    }
    swatches_->setExclusive(true);
    emitPreview();
}

void AppearanceDialog::chooseImage()
{
    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Зображення для теми"), QString(),
        QStringLiteral("Зображення (*.jpg *.jpeg *.png *.bmp *.webp)"));
    if (file.isEmpty()) return;
    QString error;
    if (!theme::importBackground(file, destination_, &error)) {
        QMessageBox::warning(this, windowTitle(), error);
        return;
    }
    settings_.backgroundImage = destination_;
    refreshPreview();
    emitPreview();
}

void AppearanceDialog::removeImage()
{
    settings_.backgroundImage.clear();
    settings_.accentFromImage = false;
    QFile::remove(destination_);
    refreshPreview();
    emitPreview();
}

void AppearanceDialog::refreshPreview()
{
    const bool hasImage = !settings_.backgroundImage.isEmpty();
    fromImage_->setEnabled(hasImage);
    {
        const QSignalBlocker block(fromImage_);
        fromImage_->setChecked(hasImage && settings_.accentFromImage);
    }
    if (hasImage) {
        const QPixmap pixmap(settings_.backgroundImage);
        imageLabel_->setPixmap(pixmap.scaledToHeight(110, Qt::SmoothTransformation));
    } else {
        imageLabel_->setPixmap(QPixmap());
        imageLabel_->setText(QStringLiteral("Зображення не вибрано"));
    }
}

void AppearanceDialog::emitPreview()
{
    if (preview_) preview_(settings_);
}

} // namespace dmu
