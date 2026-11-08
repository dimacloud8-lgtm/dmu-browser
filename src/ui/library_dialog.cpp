#include "library_dialog.h"

#include "data/url_record_store.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QTableWidget>
#include <QTabWidget>
#include <QVBoxLayout>

namespace dmu {

RecordPanel::RecordPanel(UrlRecordStore *store, bool showTime, QWidget *parent)
    : QWidget(parent), store_(store), showTime_(showTime)
{
    auto *layout = new QVBoxLayout(this);
    search_ = new QLineEdit(this);
    search_->setPlaceholderText(QStringLiteral("Пошук"));
    search_->setClearButtonEnabled(true);
    layout->addWidget(search_);

    table_ = new QTableWidget(0, showTime ? 3 : 2, this);
    QStringList headers{QStringLiteral("Назва"), QStringLiteral("Адреса")};
    if (showTime) headers << QStringLiteral("Час");
    table_->setHorizontalHeaderLabels(headers);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setColumnWidth(0, 260);
    table_->setColumnWidth(1, 320);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(table_, 1);

    auto *buttons = new QHBoxLayout;
    auto *open = new QPushButton(QStringLiteral("Відкрити"), this);
    auto *remove = new QPushButton(QStringLiteral("Видалити"), this);
    auto *clear = new QPushButton(QStringLiteral("Очистити все"), this);
    buttons->addWidget(open);
    buttons->addWidget(remove);
    buttons->addStretch(1);
    buttons->addWidget(clear);
    layout->addLayout(buttons);

    connect(search_, &QLineEdit::textChanged, this, &RecordPanel::refresh);
    connect(store_, &UrlRecordStore::changed, this, &RecordPanel::refresh);
    connect(open, &QPushButton::clicked, this, [this] {
        if (const QUrl url = selectedUrl(); url.isValid()) emit openRequested(url);
    });
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this] {
        if (const QUrl url = selectedUrl(); url.isValid()) emit openRequested(url);
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        if (const QUrl url = selectedUrl(); url.isValid()) store_->remove(url);
    });
    connect(clear, &QPushButton::clicked, store_, &UrlRecordStore::clear);
    refresh();
}

QUrl RecordPanel::selectedUrl() const
{
    const int row = table_->currentRow();
    if (row < 0) return {};
    return QUrl(table_->item(row, 1)->data(Qt::UserRole).toString());
}

void RecordPanel::refresh()
{
    const QList<UrlRecord> records = store_->search(search_->text());
    table_->setRowCount(static_cast<int>(records.size()));
    for (int row = 0; row < records.size(); ++row) {
        const UrlRecord &record = records.at(row);
        table_->setItem(row, 0, new QTableWidgetItem(
            record.title.isEmpty() ? record.url.host() : record.title));
        auto *address = new QTableWidgetItem(record.url.toDisplayString());
        address->setData(Qt::UserRole, record.url.toString(QUrl::FullyEncoded));
        table_->setItem(row, 1, address);
        if (showTime_) {
            table_->setItem(row, 2, new QTableWidgetItem(
                QLocale().toString(record.time, QLocale::ShortFormat)));
        }
    }
}

LibraryDialog::LibraryDialog(UrlRecordStore *bookmarks, UrlRecordStore *history,
                             int initialTab, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Закладки та історія"));
    resize(860, 480);

    auto *layout = new QVBoxLayout(this);
    auto *tabs = new QTabWidget(this);
    auto *bookmarkPanel = new RecordPanel(bookmarks, false, tabs);
    auto *historyPanel = new RecordPanel(history, true, tabs);
    tabs->addTab(bookmarkPanel, QStringLiteral("Закладки"));
    tabs->addTab(historyPanel, QStringLiteral("Історія"));
    tabs->setCurrentIndex(initialTab);
    layout->addWidget(tabs);

    connect(bookmarkPanel, &RecordPanel::openRequested, this, &LibraryDialog::openRequested);
    connect(historyPanel, &RecordPanel::openRequested, this, &LibraryDialog::openRequested);
}

} // namespace dmu
