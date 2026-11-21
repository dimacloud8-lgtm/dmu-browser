#pragma once

#include "sync/cloud_sync.h"

#include <QDialog>
#include <QUrl>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

namespace dmu::sync {
class SyncService;
}

namespace dmu {

// Налаштування хмарної синхронізації: папка, парольна фраза, що синхронізувати, вкладки інших пристроїв.
class CloudSyncDialog final : public QDialog
{
    Q_OBJECT

public:
    // `historyAllowed` — політика організації дозволяє історію.
    CloudSyncDialog(sync::SyncService &service, bool historyAllowed, QWidget *parent = nullptr);

    void showStatus(const QString &text, bool error);
    void showDevices(const QList<QPair<QString, sync::Device>> &devices);
    void setBusy(bool busy);

signals:
    void syncRequested();
    void openRequested(const QUrl &url);

private:
    void chooseFolder();
    void savePassphrase();
    void storeOptions();
    void disableSync();
    void refresh();

    sync::SyncService &service_;
    bool historyAllowed_;
    QLabel *folderLabel_{};
    QLineEdit *passphrase_{};
    QLabel *passphraseHint_{};
    QCheckBox *bookmarks_{};
    QCheckBox *history_{};
    QCheckBox *tabs_{};
    QCheckBox *settings_{};
    QCheckBox *auto_{};
    QPushButton *syncButton_{};
    QLabel *status_{};
    QListWidget *devices_{};
    bool busy_{false};
};

} // namespace dmu
