#include "cloud_sync_dialog.h"

#include "sync/sync_service.h"

#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace dmu {

CloudSyncDialog::CloudSyncDialog(sync::SyncService &service, bool historyAllowed, QWidget *parent)
    : QDialog(parent), service_(service), historyAllowed_(historyAllowed)
{
    setWindowTitle(QStringLiteral("Хмарна синхронізація"));
    resize(560, 620);
    auto *layout = new QVBoxLayout(this);

    auto *intro = new QLabel(QStringLiteral(
        "Дані зберігаються в одному зашифрованому файлі «%1» у папці, яку ви обираєте (OneDrive, Google Drive, "
        "Syncthing, мережева папка). Власного сервера немає: шифрування AES-256 на вашому пристрої, ключ виводиться "
        "з парольної фрази. Паролі сайтів не синхронізуються (використовуйте експорт сховища).")
            .arg(QString::fromLatin1(sync::FileName)));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    layout->addWidget(new QLabel(QStringLiteral("<b>1. Папка</b>")));
    folderLabel_ = new QLabel;
    folderLabel_->setWordWrap(true);
    layout->addWidget(folderLabel_);
    auto *folderButton = new QPushButton(QStringLiteral("Обрати папку…"));
    connect(folderButton, &QPushButton::clicked, this, &CloudSyncDialog::chooseFolder);
    layout->addWidget(folderButton, 0, Qt::AlignLeft);

    layout->addWidget(new QLabel(QStringLiteral("<b>2. Парольна фраза</b>")));
    passphraseHint_ = new QLabel;
    passphraseHint_->setWordWrap(true);
    layout->addWidget(passphraseHint_);
    passphrase_ = new QLineEdit;
    passphrase_->setEchoMode(QLineEdit::Password);
    passphrase_->setPlaceholderText(QStringLiteral("Парольна фраза"));
    layout->addWidget(passphrase_);
    auto *saveButton = new QPushButton(QStringLiteral("Зберегти фразу"));
    connect(saveButton, &QPushButton::clicked, this, &CloudSyncDialog::savePassphrase);
    layout->addWidget(saveButton, 0, Qt::AlignLeft);

    layout->addWidget(new QLabel(QStringLiteral("<b>Що синхронізувати</b>")));
    bookmarks_ = new QCheckBox(QStringLiteral("Закладки"));
    history_ = new QCheckBox(QStringLiteral("Історія"));
    tabs_ = new QCheckBox(QStringLiteral("Відкриті вкладки (лише звичайні; приватні й Tor не передаються)"));
    settings_ = new QCheckBox(QStringLiteral("Налаштування браузера (без секретів, Tor-адреси та згоди AI)"));
    auto_ = new QCheckBox(QStringLiteral("Автосинхронізація (при запуску, закритті та періодично)"));
    for (QCheckBox *box : {bookmarks_, history_, tabs_, settings_, auto_}) {
        layout->addWidget(box);
        connect(box, &QCheckBox::toggled, this, &CloudSyncDialog::storeOptions);
    }
    if (!historyAllowed_) {
        history_->setEnabled(false);
        history_->setToolTip(QStringLiteral("Вимкнено політикою організації"));
    }

    syncButton_ = new QPushButton(QStringLiteral("Синхронізувати зараз"));
    connect(syncButton_, &QPushButton::clicked, this, &CloudSyncDialog::syncRequested);
    layout->addWidget(syncButton_, 0, Qt::AlignLeft);
    status_ = new QLabel;
    status_->setWordWrap(true);
    layout->addWidget(status_);

    layout->addWidget(new QLabel(QStringLiteral("<b>Вкладки з інших пристроїв</b> (подвійний клік відкриває)")));
    devices_ = new QListWidget;
    layout->addWidget(devices_, 1);
    connect(devices_, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        const QUrl url(item->data(Qt::UserRole).toString());
        if (url.isValid()) emit openRequested(url);
    });

    auto *off = new QPushButton(QStringLiteral("Вимкнути синхронізацію на цьому пристрої"));
    connect(off, &QPushButton::clicked, this, &CloudSyncDialog::disableSync);
    layout->addWidget(off, 0, Qt::AlignLeft);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
    layout->addWidget(buttons);
    refresh();
}

void CloudSyncDialog::refresh()
{
    const sync::Config c = service_.config();
    folderLabel_->setText(c.folder.isEmpty() ? QStringLiteral("Папку не обрано") : QDir::toNativeSeparators(c.folder));
    passphraseHint_->setText(service_.hasPassphrase()
        ? QStringLiteral("Фразу збережено на цьому пристрої (DPAPI). На всіх пристроях вона має бути однаковою.")
        : QStringLiteral("Мінімум %1 символів. Відновити фразу неможливо: без неї дані з файлу не прочитати.").arg(sync::MinPassphrase));
    const QSignalBlocker b1(bookmarks_), b2(history_), b3(tabs_), b4(settings_), b5(auto_);
    bookmarks_->setChecked(c.options.bookmarks);
    history_->setChecked(c.options.history && historyAllowed_);
    tabs_->setChecked(c.options.tabs);
    settings_->setChecked(c.options.settings);
    auto_->setChecked(c.autoSync);
    syncButton_->setEnabled(!busy_ && c.enabled && service_.hasPassphrase());
}

void CloudSyncDialog::chooseFolder()
{
    const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Папка для файлу синхронізації"), service_.config().folder);
    if (dir.isEmpty()) return;
    sync::Config c = service_.config();
    c.folder = dir;
    service_.setConfig(c);
    refresh();
}

void CloudSyncDialog::savePassphrase()
{
    if (!service_.setPassphrase(passphrase_->text().trimmed())) {
        QMessageBox::warning(this, windowTitle(),
            QStringLiteral("Не вдалося зберегти фразу: потрібно щонайменше %1 символів і доступ до захисту Windows (DPAPI).").arg(sync::MinPassphrase));
        return;
    }
    passphrase_->clear();
    refresh();
}

void CloudSyncDialog::storeOptions()
{
    sync::Config c = service_.config();
    c.options = {bookmarks_->isChecked(), history_->isChecked() && historyAllowed_, tabs_->isChecked(), settings_->isChecked()};
    c.autoSync = auto_->isChecked();
    service_.setConfig(c);
}

void CloudSyncDialog::disableSync()
{
    const auto answer = QMessageBox::question(this, windowTitle(),
        QStringLiteral("Фразу й стан синхронізації на цьому пристрої буде забуто. Файл у папці та локальні дані не змінюються. Вимкнути?"));
    if (answer != QMessageBox::Yes) return;
    service_.reset();
    devices_->clear();
    showStatus(QStringLiteral("Синхронізацію вимкнено. Файл у папці не змінено."), false);
    refresh();
}

void CloudSyncDialog::showStatus(const QString &text, bool error)
{
    status_->setStyleSheet(error ? QStringLiteral("color:#c62828") : QString());
    status_->setText(text);
}

void CloudSyncDialog::showDevices(const QList<QPair<QString, sync::Device>> &devices)
{
    devices_->clear();
    for (const auto &entry : devices) {
        auto *header = new QListWidgetItem(QStringLiteral("%1 · %2").arg(entry.second.name, QDateTime::fromMSecsSinceEpoch(entry.second.time).toString(Qt::TextDate)));
        header->setFlags(Qt::NoItemFlags);
        devices_->addItem(header);
        for (const sync::Tab &tab : entry.second.tabs) {
            auto *item = new QListWidgetItem(QStringLiteral("   %1").arg(tab.title.isEmpty() ? tab.url : tab.title));
            item->setData(Qt::UserRole, tab.url);
            item->setToolTip(tab.url);
            devices_->addItem(item);
        }
    }
}

void CloudSyncDialog::setBusy(bool busy)
{
    busy_ = busy;
    refresh();
}

} // namespace dmu
