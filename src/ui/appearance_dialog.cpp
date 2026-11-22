#include "appearance_dialog.h"

#include "background_editor_dialog.h"
#include "background_preview.h"
#include "theme.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QIcon>
#include <QPixmap>
#include <QScrollArea>
#include <algorithm>
#include <QScreen>
#include <QGuiApplication>
#include <QFileInfo>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

namespace dmu {

AppearanceDialog::AppearanceDialog(const Settings &current, QString backgroundDestination,
                                   std::function<void(const Settings &)> preview, QWidget *parent)
    : QDialog(parent), settings_(current), original_(current),
      destination_(std::move(backgroundDestination)), preview_(std::move(preview))
{
    setWindowTitle(QStringLiteral("Оформлення"));
    libraryDir_ = QFileInfo(destination_).absolutePath() + QStringLiteral("/library");
    // Content scrolls (the dialog is taller than many screens); the buttons stay visible at the bottom.
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setWindowFlag(Qt::WindowMinMaxButtonsHint, true);
    setSizeGripEnabled(true);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(8, 8, 8, 8);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget(scroll);
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(4, 4, 8, 4);
    layout->setSpacing(8);
    scroll->setWidget(body);
    outer->addWidget(scroll, 1);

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

    // --- ready-made themes (mode + accent + background in one click)
    auto *presetBox = new QGroupBox(QStringLiteral("Готові теми"), this);
    auto *presetLayout = new QGridLayout(presetBox);
    int presetIndex = 0;
    for (const theme::ThemePreset &preset : theme::themePresets()) {
        auto *button = new QToolButton(presetBox);
        button->setText(preset.name);
        button->setToolTip(preset.name);
        button->setIcon(QIcon(theme::backgroundResourcePath(preset.background, true)));
        button->setIconSize(QSize(96, 60));
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        presetLayout->addWidget(button, presetIndex / 4, presetIndex % 4);
        ++presetIndex;
        connect(button, &QToolButton::clicked, this, [this, preset] { applyPreset(preset); });
    }
    layout->insertWidget(0, presetBox);

    // --- start-page background
    auto *imageBox = new QGroupBox(QStringLiteral("Фон стартової сторінки"), this);
    auto *imageLayout = new QVBoxLayout(imageBox);
    auto *grid = new QGridLayout;
    backgrounds_ = new QButtonGroup(this);
    constexpr int Columns = 4;
    int index = 0;
    const auto addTile = [&](const QString &id, const QString &title, const QString &thumbnail) {
        auto *tile = new QToolButton(imageBox);
        tile->setCheckable(true);
        tile->setText(title);
        tile->setToolTip(title);
        tile->setProperty("backgroundId", id);
        tile->setIconSize(QSize(120, 75));
        tile->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        if (!thumbnail.isEmpty()) tile->setIcon(QIcon(thumbnail));
        backgrounds_->addButton(tile);
        grid->addWidget(tile, index / Columns, index % Columns);
        ++index;
        return tile;
    };
    const auto none = addTile(QStringLiteral("none"), QStringLiteral("Без фону"), {});
    connect(none, &QToolButton::clicked, this, [this] { selectBackground(QStringLiteral("none")); });
    for (const theme::Background &background : theme::backgrounds()) {
        const auto tile = addTile(background.id, background.name, theme::backgroundResourcePath(background.id, true));
        connect(tile, &QToolButton::clicked, this, [this, id = background.id] { selectBackground(id); });
    }
    backgrounds_->setExclusive(true);
    imageLayout->addLayout(grid);

    // --- library of the user's own pictures (still and animated)
    auto *libraryLabel = new QLabel(QStringLiteral("Мої зображення (JPG, PNG, WebP, GIF — у т.ч. анімовані):"), imageBox);
    imageLayout->addWidget(libraryLabel);
    auto *libraryHost = new QWidget(imageBox);
    libraryGrid_ = new QGridLayout(libraryHost);
    libraryGrid_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    library_ = new QButtonGroup(this);
    library_->setExclusive(false);
    auto *libraryScroll = new QScrollArea(imageBox);
    libraryScroll->setWidgetResizable(true);
    libraryScroll->setMinimumHeight(110);
    libraryScroll->setMaximumHeight(200);
    libraryScroll->setWidget(libraryHost);
    imageLayout->addWidget(libraryScroll);

    auto *imageButtons = new QHBoxLayout;
    auto *choose = new QPushButton(QStringLiteral("Додати зображення…"), imageBox);
    editButton_ = new QPushButton(QStringLiteral("Розширений редактор…"), imageBox);
    removeButton_ = new QPushButton(QStringLiteral("Видалити з бібліотеки"), imageBox);
    imageButtons->addWidget(choose);
    imageButtons->addWidget(editButton_);
    imageButtons->addWidget(removeButton_);
    imageButtons->addStretch(1);
    imageLayout->addLayout(imageButtons);

    // --- live preview: drag to move the picture, wheel (or the slider) to zoom, the start page behind follows
    fitPanel_ = new QWidget(imageBox);
    auto *fitLayout = new QVBoxLayout(fitPanel_);
    fitLayout->setContentsMargins(0, 0, 0, 0);
    fitLayout->addWidget(new QLabel(QStringLiteral("Попередній перегляд і положення (перетягніть зображення, коліщатко — масштаб):"), fitPanel_));
    livePreview_ = new BackgroundPreview(fitPanel_);
    livePreview_->setMinimumSize(280, 150);
    livePreview_->setMaximumHeight(220);
    fitLayout->addWidget(livePreview_);
    auto *fitRow = new QHBoxLayout;
    fitBox_ = new QComboBox(fitPanel_);
    fitBox_->addItem(QStringLiteral("Заповнити"), QStringLiteral("cover"));
    fitBox_->addItem(QStringLiteral("Вмістити"), QStringLiteral("contain"));
    fitBox_->addItem(QStringLiteral("Розтягнути"), QStringLiteral("stretch"));
    fitBox_->addItem(QStringLiteral("По центру"), QStringLiteral("center"));
    zoomLabel_ = new QLabel(fitPanel_);
    zoomSlider_ = new QSlider(Qt::Horizontal, fitPanel_);
    zoomSlider_->setRange(100, 300);
    auto *resetPosition = new QPushButton(QStringLiteral("Скинути положення"), fitPanel_);
    fitRow->addWidget(fitBox_);
    fitRow->addWidget(zoomLabel_);
    fitRow->addWidget(zoomSlider_, 1);
    fitRow->addWidget(resetPosition);
    fitLayout->addLayout(fitRow);
    imageLayout->addWidget(fitPanel_);
    livePreview_->onPan = [this](int x, int y) {
        settings_.backgroundPosX = x;
        settings_.backgroundPosY = y;
        syncControls();
        emitPreview();
    };
    livePreview_->onZoom = [this](int zoom) {
        settings_.backgroundZoom = zoom;
        syncControls();
        emitPreview();
    };
    connect(fitBox_, &QComboBox::currentIndexChanged, this, [this] {
        settings_.backgroundFit = fitBox_->currentData().toString();
        syncControls();
        emitPreview();
    });
    connect(zoomSlider_, &QSlider::valueChanged, this, [this](int zoom) {
        settings_.backgroundZoom = zoom;
        syncControls();
        emitPreview();
    });
    connect(resetPosition, &QPushButton::clicked, this, [this] {
        settings_.backgroundFit = QStringLiteral("cover");
        settings_.backgroundZoom = 100;
        settings_.backgroundPosX = 50;
        settings_.backgroundPosY = 50;
        syncControls();
        emitPreview();
    });

    dimLabel_ = new QLabel(imageBox);
    dim_ = new QSlider(Qt::Horizontal, imageBox);
    dim_->setRange(0, 80);
    dim_->setSingleStep(5);
    dim_->setPageStep(10);
    dim_->setValue(settings_.backgroundDim);
    imageLayout->addWidget(dimLabel_);
    imageLayout->addWidget(dim_);
    layout->addWidget(imageBox);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    outer->addWidget(buttons);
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
        settings_.accentFromImage = on && !theme::startBackgroundImage(settings_).isNull();
        emitPreview();
    });
    connect(choose, &QPushButton::clicked, this, &AppearanceDialog::chooseImage);
    connect(removeButton_, &QPushButton::clicked, this, &AppearanceDialog::removeImage);
    connect(editButton_, &QPushButton::clicked, this, &AppearanceDialog::editBackground);
    connect(dim_, &QSlider::valueChanged, this, [this](int value) {
        settings_.backgroundDim = (value + 2) / 5 * 5;  // 5 % steps
        syncControls();
        emitPreview();
    });

    // select the swatch matching the current accent, if any
    for (QAbstractButton *button : swatches_->buttons()) {
        if (button->property("color").toString().compare(settings_.accentColor, Qt::CaseInsensitive) == 0) {
            button->setChecked(true);
        }
    }
    refreshBackgrounds();
    syncControls();

    // Fit the screen: as much as the content needs, but not more than 85 % of the usable area.
    const QRect area = (parent ? parent->screen() : QGuiApplication::primaryScreen())->availableGeometry();
    resize(std::min(640, area.width() * 85 / 100), std::min(body->sizeHint().height() + 70, area.height() * 85 / 100));
    setMinimumSize(std::min(420, area.width()), std::min(300, area.height()));
}

void AppearanceDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    syncControls();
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

void AppearanceDialog::applyPreset(const theme::ThemePreset &preset)
{
    settings_.themeMode = preset.mode;
    settings_.accentColor = preset.accent.name();
    settings_.accentFromImage = false;
    settings_.startBackground = preset.background;
    {
        const QSignalBlocker lightBlock(light_), darkBlock(dark_), systemBlock(system_);
        (preset.mode == QLatin1String("dark") ? dark_ : light_)->setChecked(true);
    }
    swatches_->setExclusive(false);
    for (QAbstractButton *button : swatches_->buttons()) {
        button->setChecked(button->property("color").toString().compare(preset.accent.name(), Qt::CaseInsensitive) == 0);
    }
    swatches_->setExclusive(true);
    syncControls();
    emitPreview();
}

void AppearanceDialog::selectBackground(const QString &id)
{
    settings_.startBackground = id;
    if (theme::startBackgroundImage(settings_).isNull()) settings_.accentFromImage = false;  // none / animated
    syncControls();
    emitPreview();
}

void AppearanceDialog::selectLibraryImage(const QString &path)
{
    settings_.backgroundImage = path;
    settings_.startBackground = QStringLiteral("custom");
    refreshBackgrounds();
    emitPreview();
}

void AppearanceDialog::chooseImage()
{
    const QStringList files = QFileDialog::getOpenFileNames(this, QStringLiteral("Зображення для теми"), QString(),
        QStringLiteral("Зображення (*.jpg *.jpeg *.png *.bmp *.webp *.gif)"));
    QString lastSaved;
    for (const QString &file : files) {
        QString saved, notice, error;
        if (!theme::importToLibrary(file, libraryDir_, &saved, &notice, &error)) {
            QMessageBox::warning(this, windowTitle(), error);
            continue;
        }
        if (!notice.isEmpty()) QMessageBox::information(this, windowTitle(), notice);
        lastSaved = saved;
    }
    if (lastSaved.isEmpty()) {
        refreshBackgrounds();  // a cancelled pick must not change the selection
        return;
    }
    selectLibraryImage(lastSaved);
}

void AppearanceDialog::removeImage()
{
    if (settings_.backgroundImage.isEmpty()) return;
    const QString path = settings_.backgroundImage;
    if (!theme::removeFromLibrary(libraryDir_, path) && QFileInfo(path).absoluteFilePath() == QFileInfo(destination_).absoluteFilePath()) {
        QFile::remove(destination_);  // the single image of older versions
    }
    settings_.backgroundImage.clear();
    if (settings_.startBackground == QLatin1String("custom")) {
        settings_.startBackground = QStringLiteral("none");
        settings_.accentFromImage = false;
    }
    refreshBackgrounds();
    syncControls();
    emitPreview();
}

void AppearanceDialog::editBackground()
{
    BackgroundEditorDialog editor(settings_, libraryDir_, this);
    if (editor.exec() != QDialog::Accepted) return;
    settings_.backgroundFit = editor.result().backgroundFit;
    settings_.backgroundZoom = editor.result().backgroundZoom;
    settings_.backgroundPosX = editor.result().backgroundPosX;
    settings_.backgroundPosY = editor.result().backgroundPosY;
    settings_.backgroundBlur = editor.result().backgroundBlur;
    settings_.backgroundImage = editor.result().backgroundImage;
    settings_.startBackground = editor.result().startBackground;
    refreshBackgrounds();
    emitPreview();
}

// Rebuilds the thumbnails of the user's own pictures.
void AppearanceDialog::refreshBackgrounds()
{
    for (QAbstractButton *button : library_->buttons()) {
        library_->removeButton(button);
        libraryGrid_->removeWidget(button);
        button->deleteLater();
    }
    QStringList paths = theme::libraryImages(libraryDir_);
    if (QFileInfo::exists(destination_) && !paths.contains(QFileInfo(destination_).absoluteFilePath())) {
        paths.append(QFileInfo(destination_).absoluteFilePath());  // the single image of older versions
    }
    if (!settings_.backgroundImage.isEmpty() && !paths.contains(settings_.backgroundImage)
        && QFileInfo::exists(settings_.backgroundImage)) {
        paths.append(settings_.backgroundImage);
    }
    constexpr int Columns = 5;
    int index = 0;
    for (const QString &path : std::as_const(paths)) {
        auto *tile = new QToolButton(libraryGrid_->parentWidget());
        tile->setCheckable(true);
        tile->setProperty("libraryPath", path);
        tile->setIconSize(QSize(100, 62));
        tile->setIcon(QIcon(QPixmap(path).scaled(QSize(200, 124), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation)));
        const bool animated = theme::isAnimatedImageFile(path);
        tile->setText(animated ? QStringLiteral("▶ анімація") : QString());
        tile->setToolButtonStyle(animated ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonIconOnly);
        tile->setToolTip(QFileInfo(path).fileName());
        library_->addButton(tile);
        libraryGrid_->addWidget(tile, index / Columns, index % Columns);
        connect(tile, &QToolButton::clicked, this, [this, path] { selectLibraryImage(path); });
        ++index;
    }
    syncControls();
}

// Brings checkable controls in line with settings_.
void AppearanceDialog::syncControls()
{
    for (QAbstractButton *button : backgrounds_->buttons()) {
        const QSignalBlocker block(button);
        button->setChecked(button->property("backgroundId").toString() == settings_.startBackground);
    }
    const bool custom = settings_.startBackground == QLatin1String("custom");
    for (QAbstractButton *button : library_->buttons()) {
        const QSignalBlocker block(button);
        button->setChecked(custom && button->property("libraryPath").toString() == settings_.backgroundImage);
    }
    removeButton_->setEnabled(custom && !settings_.backgroundImage.isEmpty());
    editButton_->setEnabled(!theme::isAnimatedBackground(settings_.startBackground) && theme::hasStartBackground(settings_));
    const bool hasImage = !theme::startBackgroundImage(settings_).isNull();  // animated: no image to sample
    fromImage_->setEnabled(hasImage);
    {
        const QSignalBlocker block(fromImage_);
        fromImage_->setChecked(hasImage && settings_.accentFromImage);
    }
    dim_->setEnabled(theme::hasStartBackground(settings_));
    {
        const QSignalBlocker block(dim_);
        dim_->setValue(settings_.backgroundDim);
    }
    dimLabel_->setText(QStringLiteral("Затемнення фону: %1 %").arg(settings_.backgroundDim));

    // live preview: shown for picture backgrounds (built-in CSS animations have no picture to place)
    const bool placeable = !theme::isAnimatedBackground(settings_.startBackground) && theme::hasStartBackground(settings_);
    fitPanel_->setVisible(placeable);
    if (placeable) {
        const QString key = settings_.startBackground + QLatin1Char('|') + settings_.backgroundImage;
        if (key != previewKey_) {  // reload the picture only when it changed (an animation must not restart on every slider move)
            previewKey_ = key;
            const QString path = custom ? settings_.backgroundImage : QString();
            if (custom && theme::isAnimatedImageFile(path)) livePreview_->setAnimation(path);
            else livePreview_->setStill(theme::startBackgroundImage(settings_));
        }
        {
            const QSignalBlocker b1(fitBox_), b2(zoomSlider_);
            fitBox_->setCurrentIndex(std::max(0, fitBox_->findData(settings_.backgroundFit)));
            zoomSlider_->setValue(settings_.backgroundZoom);
        }
        zoomLabel_->setText(QStringLiteral("Масштаб %1 %").arg(settings_.backgroundZoom));
        livePreview_->setParams(settings_.backgroundFit, settings_.backgroundZoom, settings_.backgroundPosX,
                                settings_.backgroundPosY, settings_.backgroundDim);
    } else {
        previewKey_.clear();
    }
}

void AppearanceDialog::emitPreview()
{
    if (preview_) preview_(settings_);
}

} // namespace dmu
