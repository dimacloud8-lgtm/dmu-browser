#include "extensions_dialog.h"

#include "extensions/extension_store.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace dmu {

ExtensionsDialog::ExtensionsDialog(ExtensionStore *store, QWidget *parent)
    : QDialog(parent), store_(store)
{
    setWindowTitle(QStringLiteral("Розширення"));
    resize(820, 460);
    auto *layout = new QVBoxLayout(this);

    auto *note = new QLabel(QStringLiteral(
        "DMU запускає <b>content-скрипти</b>: розширення зі скриптами/стилями для сайтів "
        "(manifest.json) та userscripts (.user.js). Розширення з Chrome Web Store, яким потрібні "
        "chrome.* API, фонові сторінки чи кнопки на панелі, не працюють.<br>"
        "<b>Встановлюйте лише довірені розширення:</b> вони читають і змінюють вміст сторінок. "
        "Вони вимкнені в приватних і Tor-вікнах. Зміни діють після перезавантаження сторінки."), this);
    note->setWordWrap(true);
    layout->addWidget(note);

    table_ = new QTableWidget(0, 4, this);
    table_->setHorizontalHeaderLabels({QStringLiteral("Увімк."), QStringLiteral("Назва"),
                                       QStringLiteral("Версія"), QStringLiteral("Сайти / застереження")});
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setColumnWidth(0, 60);
    table_->setColumnWidth(1, 220);
    table_->setColumnWidth(2, 80);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(table_, 1);

    auto *buttons = new QHBoxLayout;
    auto *folder = new QPushButton(QStringLiteral("Додати з папки…"), this);
    auto *file = new QPushButton(QStringLiteral("Додати файл (.zip, .user.js)…"), this);
    auto *remove = new QPushButton(QStringLiteral("Видалити"), this);
    auto *open = new QPushButton(QStringLiteral("Відкрити папку розширень"), this);
    for (auto *button : {folder, file, remove, open}) buttons->addWidget(button);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    connect(folder, &QPushButton::clicked, this, &ExtensionsDialog::installFromFolder);
    connect(file, &QPushButton::clicked, this, &ExtensionsDialog::installFromFile);
    connect(remove, &QPushButton::clicked, this, &ExtensionsDialog::removeSelected);
    connect(open, &QPushButton::clicked, this, [this] {
        QDir().mkpath(store_->rootDirectory());
        QDesktopServices::openUrl(QUrl::fromLocalFile(store_->rootDirectory()));
    });
    connect(store_, &ExtensionStore::changed, this, &ExtensionsDialog::refresh);
    connect(table_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (refreshing_ || item->column() != 0) return;
        store_->setEnabled(item->data(Qt::UserRole).toString(), item->checkState() == Qt::Checked);
    });
    refresh();
}

void ExtensionsDialog::refresh()
{
    refreshing_ = true;
    const auto &list = store_->extensions();
    table_->setRowCount(static_cast<int>(list.size()));
    for (int row = 0; row < list.size(); ++row) {
        const Extension &extension = list.at(row);
        auto *check = new QTableWidgetItem;
        check->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        check->setCheckState(extension.enabled ? Qt::Checked : Qt::Unchecked);
        check->setData(Qt::UserRole, extension.id);
        table_->setItem(row, 0, check);
        table_->setItem(row, 1, new QTableWidgetItem(extension.name));
        table_->setItem(row, 2, new QTableWidgetItem(extension.version));
        QString details = extension.allMatches().join(QStringLiteral(", "));
        if (!extension.warnings.isEmpty()) details += QStringLiteral("  ⚠ ") + extension.warnings.join(QStringLiteral("; "));
        auto *item = new QTableWidgetItem(details);
        item->setToolTip(extension.description);
        table_->setItem(row, 3, item);
    }
    refreshing_ = false;
}

void ExtensionsDialog::reportError(const QString &message)
{
    QMessageBox::warning(this, windowTitle(), message);
}

bool ExtensionsDialog::confirmInstall(const QString &name, const QString &version,
                                      const QStringList &matches, const QStringList &warnings)
{
    QStringList shown = matches.mid(0, 8);
    if (matches.size() > 8) shown << QStringLiteral("… ще %1").arg(matches.size() - 8);
    QString text = QStringLiteral("Встановити «%1» %2?\n\nРозширення зможе читати й змінювати сторінки за адресами:\n• %3")
                       .arg(name, version, shown.join(QStringLiteral("\n• ")));
    if (!warnings.isEmpty()) text += QStringLiteral("\n\nЗастереження:\n- ") + warnings.join(QStringLiteral("\n- "));
    return QMessageBox::question(this, windowTitle(), text, QMessageBox::Yes | QMessageBox::No,
                                 QMessageBox::No) == QMessageBox::Yes;
}

void ExtensionsDialog::installFromFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(this, QStringLiteral("Папка розширення (з manifest.json)"));
    if (folder.isEmpty()) return;
    QString error;
    const auto extension = ExtensionStore::inspectFolder(folder, &error);
    if (!extension) { reportError(error); return; }
    if (!confirmInstall(extension->name, extension->version, extension->allMatches(), extension->warnings)) return;
    if (!store_->installFolder(folder, &error)) reportError(error);
}

void ExtensionsDialog::installFromFile()
{
    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Розширення"), QString(),
        QStringLiteral("Розширення (*.zip *.user.js *.js)"));
    if (file.isEmpty()) return;
    QString error;

    if (file.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive)) {
        QTemporaryDir unpacked;
        const auto folder = ExtensionStore::extractArchive(file, &unpacked, &error);
        if (!folder) { reportError(error); return; }
        const auto extension = ExtensionStore::inspectFolder(*folder, &error);
        if (!extension) { reportError(error); return; }
        if (!confirmInstall(extension->name, extension->version, extension->allMatches(), extension->warnings)) return;
        if (!store_->installFolder(*folder, &error)) reportError(error);
        return;
    }

    QFile script(file);
    if (!script.open(QIODevice::ReadOnly) || script.size() > extensions::MaximumScriptBytes) {
        reportError(QStringLiteral("Не вдалося прочитати файл."));
        return;
    }
    const auto parsed = extensions::parseUserScript(QString::fromUtf8(script.readAll()), file, &error);
    if (!parsed) { reportError(error); return; }
    const Extension &e = parsed->extension;
    if (!confirmInstall(e.name, e.version, e.allMatches(), e.warnings)) return;
    if (!store_->installUserScript(file, &error)) reportError(error);
}

void ExtensionsDialog::removeSelected()
{
    const int row = table_->currentRow();
    if (row < 0) return;
    const QString id = table_->item(row, 0)->data(Qt::UserRole).toString();
    const QString name = table_->item(row, 1)->text();
    if (QMessageBox::question(this, windowTitle(), QStringLiteral("Видалити розширення «%1»?").arg(name))
        == QMessageBox::Yes) {
        store_->remove(id);
    }
}

} // namespace dmu
