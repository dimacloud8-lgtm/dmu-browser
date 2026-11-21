#include "browser_window.h"

#include "ui/assistant_dialog.h"
#include "ui/browser_tab.h"

#include <QStatusBar>

namespace dmu {

void BrowserWindow::showAssistant()
{
    if (options_.tor) {  // власна мережа Qt обійшла б Tor-проксі, тому в Tor-вікнах асистент вимкнено
        statusBar()->showMessage(QStringLiteral("AI-асистент вимкнено в Tor-вікнах."), 6000);
        return;
    }
    if (!assistantDialog_) {
        auto *dialog = new AssistantDialog(profileRoot_ + QStringLiteral("/ai_key.bin"), options_.isEphemeral(), this);
        dialog->setModel(settings_.aiModel);
        dialog->setConsent(settings_.aiConsent);
        connect(dialog, &AssistantDialog::modelChanged, this, [this](const QString &model) {
            userSettings_.aiModel = settings_.aiModel = model;
            if (!options_.isEphemeral()) saveSettings(dataRoot_ + QStringLiteral("/settings.ini"), userSettings_);
        });
        connect(dialog, &AssistantDialog::consentChanged, this, [this](bool consent) {
            userSettings_.aiConsent = settings_.aiConsent = consent;
            if (!options_.isEphemeral()) saveSettings(dataRoot_ + QStringLiteral("/settings.ini"), userSettings_);
        });
        assistantDialog_ = dialog;
    }
    assistantDialog_->showFor(currentTab());
}

} // namespace dmu
