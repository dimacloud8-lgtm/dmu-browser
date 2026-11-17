#include "downloads_dialog.h"

#include "net/download_manager.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLocale>
#include <QMessageBox>
#include <QShortcut>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace dmu {

namespace {
QString stateText(const DownloadRecord &record)
{
    using State = DownloadRecord::State;
    switch (record.state) {
    case State::Running:
        return record.paused ? QStringLiteral("Пауза") : QStringLiteral("Завантаження");
    case State::Completed: return QStringLiteral("Завершено");
    case State::Cancelled: return QStringLiteral("Скасовано");
    case State::Failed: return QStringLiteral("Помилка");
    }
    return {};
}

QString sizeText(const DownloadRecord &record)
{
    const QLocale locale;
    const QString received = locale.formattedDataSize(record.received);
    return record.total > 0
        ? received + QStringLiteral(" / ") + locale.formattedDataSize(record.total)
        : received;
}
} // namespace

DownloadsDialog::DownloadsDialog(DownloadManager *manager, QWidget *parent)
    : QDialog(parent), manager_(manager)
{
    setWindowTitle(QStringLiteral("Завантаження"));
    resize(760, 380);

    auto *layout = new QVBoxLayout(this);
    table_ = new QTableWidget(0, 4, this);
    table_->setHorizontalHeaderLabels({QStringLiteral("Файл"), QStringLiteral("Прогрес"),
                                       QStringLiteral("Розмір"), QStringLiteral("Стан")});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    table_->setColumnWidth(1, 160);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(table_);

    auto *buttons = new QHBoxLayout;
    auto *pause = new QPushButton(QStringLiteral("Пауза / Продовжити"), this);
    auto *cancel = new QPushButton(QStringLiteral("Скасувати"), this);
    auto *openFile = new QPushButton(QStringLiteral("Відкрити"), this);
    auto *openFolder = new QPushButton(QStringLiteral("Показати у папці"), this);
    auto *removeFromList = new QPushButton(QStringLiteral("Видалити зі списку"), this);
    auto *removeFromDisk = new QPushButton(QStringLiteral("Видалити з диска…"), this);
    auto *clear = new QPushButton(QStringLiteral("Очистити завершені"), this);
    for (auto *button : {pause, cancel, openFile, openFolder}) buttons->addWidget(button);
    buttons->addStretch(1);
    for (auto *button : {removeFromList, removeFromDisk, clear}) buttons->addWidget(button);
    layout->addLayout(buttons);

    connect(pause, &QPushButton::clicked, this, [this] {
        const int row = selectedRow();
        if (row < 0) return;
        const auto &record = manager_->records().at(row);
        record.paused ? manager_->resume(row) : manager_->pause(row);
    });
    connect(cancel, &QPushButton::clicked, this, [this] { manager_->cancel(selectedRow()); });
    connect(openFile, &QPushButton::clicked, this, [this] { openSelected(false); });
    connect(openFolder, &QPushButton::clicked, this, [this] { openSelected(true); });
    connect(removeFromList, &QPushButton::clicked, this, [this] { removeSelected(false); });
    connect(removeFromDisk, &QPushButton::clicked, this, [this] { removeSelected(true); });
    auto *deleteKey = new QShortcut(QKeySequence::Delete, table_);
    deleteKey->setContext(Qt::WidgetShortcut);
    connect(deleteKey, &QShortcut::activated, this, [this] { removeSelected(false); });
    connect(clear, &QPushButton::clicked, manager_, &DownloadManager::clearFinished);
    connect(manager_, &DownloadManager::changed, this, &DownloadsDialog::refresh);
    refresh();
}

int DownloadsDialog::selectedRow() const
{
    const int row = table_->currentRow();
    return (row >= 0 && row < manager_->records().size()) ? row : -1;
}

QList<int> DownloadsDialog::selectedRows() const
{
    QList<int> rows;
    for (const QModelIndex &index : table_->selectionModel()->selectedRows()) {
        if (index.row() >= 0 && index.row() < manager_->records().size()) rows.append(index.row());
    }
    return rows;
}

void DownloadsDialog::removeSelected(bool deleteFiles)
{
    const QList<int> rows = selectedRows();
    if (rows.isEmpty()) return;
    if (deleteFiles) {
        QStringList names;
        for (const int row : rows.mid(0, 6)) names << manager_->records().at(row).fileName;
        if (rows.size() > 6) names << QStringLiteral("… ще %1").arg(rows.size() - 6);
        const auto answer = QMessageBox::warning(this, windowTitle(),
            QStringLiteral("Видалити з диска безповоротно?\n\n• %1").arg(names.join(QStringLiteral("\n• "))),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Yes) return;
    }
    manager_->remove(rows, deleteFiles);
}

void DownloadsDialog::openSelected(bool folder)
{
    const int row = selectedRow();
    if (row < 0) return;
    const DownloadRecord &record = manager_->records().at(row);
    if (folder) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(record.filePath).absolutePath()));
    } else if (record.state == DownloadRecord::State::Completed) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(record.filePath));
    }
}

void DownloadsDialog::refresh()
{
    const int selected = table_->currentRow();
    const auto &records = manager_->records();
    table_->setRowCount(static_cast<int>(records.size()));

    for (int row = 0; row < records.size(); ++row) {
        const DownloadRecord &record = records.at(row);
        table_->setItem(row, 0, new QTableWidgetItem(record.fileName));
        table_->setItem(row, 2, new QTableWidgetItem(sizeText(record)));
        table_->setItem(row, 3, new QTableWidgetItem(stateText(record)));

        auto *bar = qobject_cast<QProgressBar *>(table_->cellWidget(row, 1));
        if (!bar) {
            bar = new QProgressBar(table_);
            table_->setCellWidget(row, 1, bar);
        }
        if (record.total > 0) {
            bar->setRange(0, 100);
            bar->setValue(static_cast<int>(record.received * 100 / record.total));
        } else {
            bar->setRange(0, record.state == DownloadRecord::State::Running ? 0 : 1);
            bar->setValue(record.state == DownloadRecord::State::Completed ? 1 : 0);
        }
    }
    if (selected >= 0 && selected < records.size()) table_->selectRow(selected);
}

} // namespace dmu
