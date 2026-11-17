#pragma once

#include "core/settings.h"

#include <QDialog>
#include <functional>

class QButtonGroup;
class QCheckBox;
class QLabel;
class QRadioButton;

namespace dmu {

// Theme mode, accent colour and background image. Changes are previewed live
// through `preview`; cancelling restores the original settings.
class AppearanceDialog final : public QDialog
{
    Q_OBJECT

public:
    AppearanceDialog(const Settings &current, QString backgroundDestination,
                     std::function<void(const Settings &)> preview, QWidget *parent = nullptr);

    // Only the appearance fields are meaningful.
    const Settings &result() const { return settings_; }

private:
    void setAccent(const QColor &color);
    void chooseImage();
    void removeImage();
    void refreshPreview();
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
    QLabel *imageLabel_{};
};

} // namespace dmu
