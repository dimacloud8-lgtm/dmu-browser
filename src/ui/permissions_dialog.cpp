#include "permissions_dialog.h"

#include "data/permission_store.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace dmu {

PermissionsDialog::PermissionsDialog(PermissionStore *store, QWidget *parent)
    : QDialog(parent), store_(store)
{
    setWindowTitle(QStringLiteral("Дозволи сайтів"));
    resize(640, 420);
    auto *layout = new QVBoxLayout(this);
    auto *note = new QLabel(QStringLiteral(
        "Відповіді, які ви попросили запам'ятати. Сайти без запису щоразу запитують дозвіл. "
        "Запис можна скасувати: тоді DMU знову питатиме."), this);
    note->setWordWrap(true);
    layout->addWidget(note);

    table_ = new QTableWidget(0, 3, this);
    table_->setHorizontalHeaderLabels({QStringLiteral("Сайт"), QStringLiteral("Дозвіл"), QStringLiteral("Відповідь")});
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setColumnWidth(0, 280);
    table_->setColumnWidth(1, 190);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(table_, 1);

    auto *buttons = new QHBoxLayout;
    auto *revoke = new QPushButton(QStringLiteral("Скасувати вибране"), this);
    auto *revokeAll = new QPushButton(QStringLiteral("Скасувати всі"), this);
    buttons->addWidget(revoke);
    buttons->addStretch(1);
    buttons->addWidget(revokeAll);
    layout->addLayout(buttons);

    connect(store_, &PermissionStore::changed, this, &PermissionsDialog::refresh);
    connect(revoke, &QPushButton::clicked, this, [this] {
        QList<QPair<QString, QString>> doomed;  // collect first: removing changes the rows
        for (const QModelIndex &index : table_->selectionModel()->selectedRows()) {
            doomed.append({table_->item(index.row(), 0)->text(), table_->item(index.row(), 0)->data(Qt::UserRole).toString()});
        }
        for (const auto &entry : doomed) store_->remove(entry.first, entry.second);
    });
    connect(revokeAll, &QPushButton::clicked, this, [this] {
        if (store_->entries().isEmpty()) return;
        if (QMessageBox::question(this, windowTitle(), QStringLiteral("Скасувати всі збережені дозволи (%1)?")
                                                           .arg(store_->entries().size())) == QMessageBox::Yes) {
            store_->clear();
        }
    });
    refresh();
}

void PermissionsDialog::refresh()
{
    const auto &entries = store_->entries();
    table_->setRowCount(static_cast<int>(entries.size()));
    for (int row = 0; row < entries.size(); ++row) {
        const PermissionStore::Entry &entry = entries.at(row);
        auto *site = new QTableWidgetItem(entry.origin);
        site->setData(Qt::UserRole, entry.key);
        table_->setItem(row, 0, site);
        table_->setItem(row, 1, new QTableWidgetItem(PermissionStore::label(entry.key)));
        table_->setItem(row, 2, new QTableWidgetItem(entry.decision == PermissionDecision::Allow
                                                         ? QStringLiteral("Дозволено") : QStringLiteral("Заблоковано")));
    }
}

} // namespace dmu
