#pragma once

#include "core/settings.h"

#include <QDialog>
#include <QString>

class QComboBox;
class QLabel;
class QPushButton;
class QSlider;

namespace dmu {

class BackgroundPreview;

// Fits the start-page picture: mode (fill / fit / stretch / centre), zoom, focal point (drag the preview),
// blur; rotates still pictures and bakes the visible area into a new library item.
class BackgroundEditorDialog final : public QDialog
{
    Q_OBJECT

public:
    BackgroundEditorDialog(const Settings &current, QString libraryDir, QWidget *parent = nullptr);

    // Only the background fields are meaningful.
    const Settings &result() const { return settings_; }

private:
    void loadSource();
    void syncControls();
    void reset();
    void rotate(int degrees);
    void bakeCrop();

    Settings settings_;
    QString libraryDir_;
    BackgroundPreview *preview_{};
    QComboBox *fit_{};
    QSlider *zoom_{};
    QSlider *posX_{};
    QSlider *posY_{};
    QSlider *blur_{};
    QLabel *zoomLabel_{};
    QLabel *blurLabel_{};
    QPushButton *rotateLeft_{};
    QPushButton *rotateRight_{};
    QPushButton *bake_{};
    QImage still_;       // first frame / still picture being edited
    bool animated_{false};
};

} // namespace dmu
