#pragma once

#include "core/policy.h"
#include "core/settings.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QSpinBox;
class QLineEdit;

namespace dmu {

class SettingsDialog final : public QDialog
{
    Q_OBJECT

public:
    SettingsDialog(const Settings &current, const Policy &policy,
                   QWidget *parent = nullptr);

    Settings result() const;

signals:
    void clearBrowsingDataRequested();

private:
    void accept() override;

    Settings original_;
    QLineEdit *homepage_{};
    QComboBox *searchEngine_{};
    QLineEdit *customSearch_{};
    QCheckBox *httpsOnly_{};
    QLineEdit *httpsExceptions_{};
    QCheckBox *sendGpc_{};
    QCheckBox *blockTrackers_{};
    QCheckBox *blockThirdPartyCookies_{};
    QCheckBox *restoreSession_{};
    QCheckBox *askDownload_{};
    QCheckBox *advancedDownloads_{};
    QCheckBox *downloadAutoSort_{};
    QSpinBox *downloadParts_{};
    QSpinBox *downloadConcurrent_{};
    QSpinBox *downloadLimit_{};
    QCheckBox *clearOnExit_{};
    QCheckBox *webgl_{};
    QCheckBox *fingerprint_{};
    QCheckBox *approxLocation_{};
    QSpinBox *autoRevoke_{};
    QComboBox *translateTarget_{};
    QCheckBox *translateOffer_{};
    QCheckBox *extensionsEnabled_{};
    QCheckBox *sleepingTabs_{};
    QCheckBox *mouseGestures_{};
    QSpinBox *sleepAfter_{};
};

} // namespace dmu
