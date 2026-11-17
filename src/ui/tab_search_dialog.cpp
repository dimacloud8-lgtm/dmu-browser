#include "tab_search_dialog.h"

#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>

namespace dmu {

TabSearchDialog::TabSearchDialog(const QList<Entry> &entries, QWidget *parent)
    : QDialog(parent), entries_(entries)
{
    setWindowTitle(QStringLiteral("Пошук по вкладках"));
    resize(560, 420);
    auto *layout = new QVBoxLayout(this);
    input_ = new QLineEdit(this);
    input_->setPlaceholderText(QStringLiteral("Назва або адреса вкладки"));
    input_->setClearButtonEnabled(true);
    list_ = new QListWidget(this);
    layout->addWidget(input_);
    layout->addWidget(list_, 1);

    connect(input_, &QLineEdit::textChanged, this, &TabSearchDialog::applyFilter);
    connect(input_, &QLineEdit::returnPressed, this, &TabSearchDialog::choose);
    connect(list_, &QListWidget::itemActivated, this, &TabSearchDialog::choose);
    applyFilter();
    input_->setFocus();
}

bool TabSearchDialog::matches(const Entry &entry, const QString &text)
{
    const QString needle = text.trimmed().toLower();
    if (needle.isEmpty()) return true;
    const QString haystack = (entry.title + QLatin1Char(' ') + entry.url.toString()).toLower();
    // every word must occur ("cam dict" finds "Cambridge Dictionary")
    for (const QString &word : needle.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (!haystack.contains(word)) return false;
    }
    return true;
}

void TabSearchDialog::applyFilter()
{
    list_->clear();
    for (const Entry &entry : entries_) {
        if (!matches(entry, input_->text())) continue;
        auto *item = new QListWidgetItem(
            (entry.sleeping ? QStringLiteral("💤 ") : QString())
            + (entry.title.isEmpty() ? entry.url.host() : entry.title)
            + QStringLiteral("  —  ") + entry.url.host());
        item->setData(Qt::UserRole, entry.index);
        item->setToolTip(entry.url.toString());
        list_->addItem(item);
    }
    if (list_->count() > 0) list_->setCurrentRow(0);
}

void TabSearchDialog::keyPressEvent(QKeyEvent *event)
{
    // Up/Down move through the results while the cursor stays in the input.
    if (event->key() == Qt::Key_Down || event->key() == Qt::Key_Up) {
        const int row = list_->currentRow() + (event->key() == Qt::Key_Down ? 1 : -1);
        if (row >= 0 && row < list_->count()) list_->setCurrentRow(row);
        return;
    }
    QDialog::keyPressEvent(event);
}

void TabSearchDialog::choose()
{
    const QListWidgetItem *item = list_->currentItem();
    if (!item) return;
    chosen_ = item->data(Qt::UserRole).toInt();
    accept();
}

} // namespace dmu
