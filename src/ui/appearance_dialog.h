#pragma once

#include "core/settings.h"
#include "ui/theme.h"

#include <QDialog>
#include <functional>

class QButtonGroup;
class QCheckBox;
class QGridLayout;
class QShowEvent;
class QComboBox;
class QLabel;
class QRadioButton;
class QSlider;
class QToolButton;

namespace dmu {

class BackgroundPreview;

// Theme mode, accent colour and start-page background (built-in, or the user's own still/animated pictures from
// a library; fitting is done in BackgroundEditorDialog). Changes are previewed live
// through `preview`; cancelling restores the original settings.
class AppearanceDialog final : public QDialog
{
    Q_OBJECT

public:
    AppearanceDialog(const Settings &current, QString backgroundDestination,
                     std::function<void(const Settings &)> preview, QWidget *parent = nullptr);

    // Only the appearance fields are meaningful.
    const Settings &result() const { return settings_; }

protected:
    void showEvent(QShowEvent *event) override;  // re-applies the visibility of the preview panel

private:
    void setAccent(const QColor &color);
    void applyPreset(const theme::ThemePreset &preset);
    void selectBackground(const QString &id);
    void chooseImage();
    void removeImage();
    void editBackground();
    void selectLibraryImage(const QString &path);
    void refreshBackgrounds();
    void syncControls();
    void emitPreview();

    Settings settings_;
    Settings original_;
    QString destination_;
    std::function<void(const Settings &)> preview_;
    QRadioButton *system_{};
    QRadioButton *light_{};
    QRadioButton *dark_{};
    QButtonGroup *swatches_{};
    QCheckBox *fromImage_{};
    QButtonGroup *backgrounds_{};
    QString libraryDir_;
    QButtonGroup *library_{};
    QGridLayout *libraryGrid_{};
    QPushButton *removeButton_{};
    QPushButton *editButton_{};
    QSlider *dim_{};
    BackgroundPreview *livePreview_{};
    QComboBox *fitBox_{};
    QSlider *zoomSlider_{};
    QLabel *zoomLabel_{};
    QWidget *fitPanel_{};
    QString previewKey_;
    QLabel *dimLabel_{};
};

} // namespace dmu
