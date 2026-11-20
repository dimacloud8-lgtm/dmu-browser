#include "downloads_dialog.h"

#include "net/download_engine.h"
#include "net/download_manager.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLocale>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QShortcut>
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

QString stateText(const dl::Task &task)
{
    switch (task.state) {
    case dl::State::Queued: return QStringLiteral("У черзі");
    case dl::State::Running: return QStringLiteral("Завантаження");
    case dl::State::Paused: return QStringLiteral("Пауза");
    case dl::State::Completed: return QStringLiteral("Завершено");
    case dl::State::Cancelled: return QStringLiteral("Скасовано");
    case dl::State::Failed:
        return task.error.isEmpty() ? QStringLiteral("Помилка") : QStringLiteral("Помилка: ") + task.error;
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

QString sizeText(const dl::Task &task)
{
    const QString received = dl::Format::size(task.received());
    return task.total > 0 ? received + QStringLiteral(" / ") + dl::Format::size(task.total) : received;
}

QString speedText(const dl::Task &task)
{
    if (task.state != dl::State::Running || task.speedBps <= 0)
        return {};
    const QString eta = dl::Format::eta(task.etaSeconds());
    return dl::Format::size(task.speedBps) + QStringLiteral("/с") + (eta.isEmpty() ? QString() : QStringLiteral(" · ") + eta);
}
} // namespace

DownloadsDialog::DownloadsDialog(DownloadManager *manager, QWidget *parent)
    : QDialog(parent), manager_(manager)
{
    setWindowTitle(QStringLiteral("Завантаження"));
    resize(900, 400);

    auto *layout = new QVBoxLayout(this);
    table_ = new QTableWidget(0, 5, this);
    table_->setHorizontalHeaderLabels({QStringLiteral("Файл"), QStringLiteral("Прогрес"), QStringLiteral("Розмір"),
                                       QStringLiteral("Швидкість"), QStringLiteral("Стан")});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    table_->setColumnWidth(1, 150);
    table_->setColumnWidth(3, 140);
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

    connect(pause, &QPushButton::clicked, this, &DownloadsDialog::togglePause);
    connect(cancel, &QPushButton::clicked, this, &DownloadsDialog::cancelSelected);
    connect(openFile, &QPushButton::clicked, this, [this] { openSelected(false); });
    connect(openFolder, &QPushButton::clicked, this, [this] { openSelected(true); });
    connect(removeFromList, &QPushButton::clicked, this, [this] { removeSelected(false); });
    connect(removeFromDisk, &QPushButton::clicked, this, [this] { removeSelected(true); });
    auto *deleteKey = new QShortcut(QKeySequence::Delete, table_);
    deleteKey->setContext(Qt::WidgetShortcut);
    connect(deleteKey, &QShortcut::activated, this, [this] { removeSelected(false); });
    connect(clear, &QPushButton::clicked, this, &DownloadsDialog::clearFinished);
    connect(manager_, &DownloadManager::changed, this, &DownloadsDialog::refresh);
    refresh();
}

int DownloadsDialog::selectedRow() const
{
    const int row = table_->currentRow();
    return (row >= 0 && row < rows_.size()) ? row : -1;
}

QList<int> DownloadsDialog::selectedRows() const
{
    QList<int> rows;
    for (const QModelIndex &index : table_->selectionModel()->selectedRows()) {
        if (index.row() >= 0 && index.row() < rows_.size()) rows.append(index.row());
    }
    return rows;
}

void DownloadsDialog::togglePause()
{
    const int row = selectedRow();
    if (row < 0) return;
    const Row &r = rows_.at(row);
    if (r.engine) {
        DownloadEngine *engine = manager_->engine();
        if (!engine) return;
        dl::isActive(r.task.state) ? engine->pause(r.task.id) : engine->resume(r.task.id);
        return;
    }
    const auto &record = manager_->records().at(r.legacyIndex);
    record.paused ? manager_->resume(r.legacyIndex) : manager_->pause(r.legacyIndex);
}

void DownloadsDialog::cancelSelected()
{
    const int row = selectedRow();
    if (row < 0) return;
    const Row &r = rows_.at(row);
    if (r.engine) {
        if (DownloadEngine *engine = manager_->engine()) engine->cancel(r.task.id);
    } else {
        manager_->cancel(r.legacyIndex);
    }
}

void DownloadsDialog::removeSelected(bool deleteFiles)
{
    const QList<int> selected = selectedRows();
    if (selected.isEmpty()) return;
    if (deleteFiles) {
        QStringList names;
        for (const int row : selected.mid(0, 6)) names << rows_.at(row).name;
        if (selected.size() > 6) names << QStringLiteral("… ще %1").arg(selected.size() - 6);
        const auto answer = QMessageBox::warning(this, windowTitle(),
            QStringLiteral("Видалити з диска безповоротно?\n\n• %1").arg(names.join(QStringLiteral("\n• "))),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Yes) return;
    }
    QList<int> legacy;
    QStringList engineIds;
    for (const int row : selected) {
        const Row &r = rows_.at(row);
        if (r.engine) engineIds << r.task.id;
        else legacy << r.legacyIndex;
    }
    // Спершу рушій: його зміни не зсувають індексів старих записів.
    if (DownloadEngine *engine = manager_->engine()) {
        for (const QString &id : engineIds) engine->remove(id, deleteFiles);
    }
    if (!legacy.isEmpty()) manager_->remove(legacy, deleteFiles);
}

void DownloadsDialog::openSelected(bool folder)
{
    const int row = selectedRow();
    if (row < 0) return;
    const Row &r = rows_.at(row);
    if (r.engine) {
        if (r.task.location.isEmpty()) return;
        if (folder)
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(r.task.location).absolutePath()));
        else if (r.task.state == dl::State::Completed)
            QDesktopServices::openUrl(QUrl::fromLocalFile(r.task.location));
        return;
    }
    const DownloadRecord &record = manager_->records().at(r.legacyIndex);
    if (folder) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(record.filePath).absolutePath()));
    } else if (record.state == DownloadRecord::State::Completed) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(record.filePath));
    }
}

void DownloadsDialog::clearFinished()
{
    if (DownloadEngine *engine = manager_->engine()) engine->clearFinished();
    manager_->clearFinished();
}

void DownloadsDialog::refresh()
{
    const int selected = table_->currentRow();

    rows_.clear();
    if (const DownloadEngine *engine = manager_->engine()) {
        for (const dl::Task &task : engine->tasks()) {
            Row r;
            r.engine = true;
            r.task = task;
            r.name = task.fileName;
            rows_.append(r);
        }
    }
    const auto &records = manager_->records();
    for (int i = 0; i < records.size(); ++i) {
        Row r;
        r.legacyIndex = i;
        r.name = records.at(i).fileName;
        rows_.append(r);
    }

    table_->setRowCount(static_cast<int>(rows_.size()));
    for (int row = 0; row < rows_.size(); ++row) {
        const Row &r = rows_.at(row);
        table_->setItem(row, 0, new QTableWidgetItem(r.name));

        auto *bar = qobject_cast<QProgressBar *>(table_->cellWidget(row, 1));
        if (!bar) {
            bar = new QProgressBar(table_);
            table_->setCellWidget(row, 1, bar);
        }

        if (r.engine) {
            const dl::Task &t = r.task;
            table_->setItem(row, 2, new QTableWidgetItem(sizeText(t)));
            table_->setItem(row, 3, new QTableWidgetItem(speedText(t)));
            table_->setItem(row, 4, new QTableWidgetItem(stateText(t)));
            const double fraction = t.fraction();
            if (fraction >= 0) {
                bar->setRange(0, 100);
                bar->setValue(static_cast<int>(fraction * 100));
            } else {
                bar->setRange(0, t.state == dl::State::Running ? 0 : 1);
                bar->setValue(0);
            }
        } else {
            const DownloadRecord &record = records.at(r.legacyIndex);
            table_->setItem(row, 2, new QTableWidgetItem(sizeText(record)));
            table_->setItem(row, 3, new QTableWidgetItem(QString()));
            table_->setItem(row, 4, new QTableWidgetItem(stateText(record)));
            if (record.total > 0) {
                bar->setRange(0, 100);
                bar->setValue(static_cast<int>(record.received * 100 / record.total));
            } else {
                bar->setRange(0, record.state == DownloadRecord::State::Running ? 0 : 1);
                bar->setValue(record.state == DownloadRecord::State::Completed ? 1 : 0);
            }
        }
    }
    if (selected >= 0 && selected < rows_.size()) table_->selectRow(selected);
}

} // namespace dmu
