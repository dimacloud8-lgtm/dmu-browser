#include "library_dialog.h"

#include "data/url_record_store.h"

#include "data/time_range.h"

#include <QComboBox>
#include <QDateTimeEdit>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QTreeWidget>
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

namespace {

// Period choices shared by the filter and the deletion dialog.
constexpr HistoryPreset Presets[] = {
    HistoryPreset::AllTime,    HistoryPreset::LastHour,   HistoryPreset::Last24Hours,
    HistoryPreset::Today,      HistoryPreset::Yesterday,  HistoryPreset::Last7Days,
    HistoryPreset::Last30Days, HistoryPreset::ThisMonth,
};

void fillPresets(QComboBox *combo, bool withCustom)
{
    for (const HistoryPreset preset : Presets) {
        combo->addItem(presetLabel(preset), static_cast<int>(preset));
    }
    if (withCustom) combo->addItem(QStringLiteral("Свій діапазон…"), -1);
}

TimeRange comboRange(const QComboBox *combo, const QDateTimeEdit *from, const QDateTimeEdit *to)
{
    const int data = combo->currentData().toInt();
    if (data < 0) return {from->dateTime(), to->dateTime()};
    return rangeFor(static_cast<HistoryPreset>(data), QDateTime::currentDateTime());
}

} // namespace

HistoryPanel::HistoryPanel(UrlRecordStore *store, QWidget *parent)
    : QWidget(parent), store_(store)
{
    auto *layout = new QVBoxLayout(this);
    auto *top = new QHBoxLayout;
    search_ = new QLineEdit(this);
    search_->setPlaceholderText(QStringLiteral("Пошук в історії"));
    search_->setClearButtonEnabled(true);
    period_ = new QComboBox(this);
    fillPresets(period_, false);
    top->addWidget(search_, 1);
    top->addWidget(new QLabel(QStringLiteral("Період:"), this));
    top->addWidget(period_);
    layout->addLayout(top);

    tree_ = new QTreeWidget(this);
    tree_->setColumnCount(3);
    tree_->setHeaderLabels({QStringLiteral("Назва"), QStringLiteral("Адреса"), QStringLiteral("Час")});
    tree_->setColumnWidth(0, 280);
    tree_->setColumnWidth(1, 340);
    tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tree_->setUniformRowHeights(true);
    layout->addWidget(tree_, 1);

    auto *buttons = new QHBoxLayout;
    auto *open = new QPushButton(QStringLiteral("Відкрити"), this);
    auto *remove = new QPushButton(QStringLiteral("Видалити вибране"), this);
    auto *byPeriod = new QPushButton(QStringLiteral("Видалити за період…"), this);
    buttons->addWidget(open);
    buttons->addWidget(remove);
    buttons->addStretch(1);
    buttons->addWidget(byPeriod);
    layout->addLayout(buttons);

    connect(search_, &QLineEdit::textChanged, this, &HistoryPanel::refresh);
    connect(period_, &QComboBox::currentIndexChanged, this, &HistoryPanel::refresh);
    connect(store_, &UrlRecordStore::changed, this, &HistoryPanel::refresh);
    const auto openCurrent = [this] {
        QTreeWidgetItem *item = tree_->currentItem();
        if (!item || !item->parent()) return;
        emit openRequested(QUrl(item->data(1, Qt::UserRole).toString()));
    };
    connect(open, &QPushButton::clicked, this, openCurrent);
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, openCurrent);
    connect(remove, &QPushButton::clicked, this, [this] { store_->removeUrls(selectedUrls()); });
    connect(byPeriod, &QPushButton::clicked, this, &HistoryPanel::deleteByPeriod);
    refresh();
}

QList<QUrl> HistoryPanel::selectedUrls() const
{
    QList<QUrl> urls;
    for (QTreeWidgetItem *item : tree_->selectedItems()) {
        if (item->parent()) {
            urls.append(QUrl(item->data(1, Qt::UserRole).toString()));
        } else {  // a day heading selects all of its rows
            for (int i = 0; i < item->childCount(); ++i) {
                urls.append(QUrl(item->child(i)->data(1, Qt::UserRole).toString()));
            }
        }
    }
    return urls;
}

void HistoryPanel::refresh()
{
    const TimeRange range = comboRange(period_, nullptr, nullptr);
    const QDate today = QDate::currentDate();
    tree_->clear();

    QTreeWidgetItem *group = nullptr;
    QDate groupDay;
    for (const UrlRecord &record : store_->search(search_->text())) {
        if (!range.contains(record.time)) continue;
        const QDate day = record.time.date();
        if (!group || day != groupDay) {
            group = new QTreeWidgetItem(tree_, {dayHeading(day, today)});
            QFont bold = group->font(0);
            bold.setBold(true);
            group->setFont(0, bold);
            groupDay = day;
        }
        auto *item = new QTreeWidgetItem(group, {
            record.title.isEmpty() ? record.url.host() : record.title,
            record.url.toDisplayString(),
            QLocale().toString(record.time.time(), QLocale::ShortFormat)});
        item->setData(1, Qt::UserRole, record.url.toString(QUrl::FullyEncoded));
    }
    tree_->expandAll();
}

void HistoryPanel::deleteByPeriod()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Видалити історію за період"));
    auto *form = new QFormLayout(&dialog);

    auto *combo = new QComboBox(&dialog);
    fillPresets(combo, true);
    combo->setCurrentIndex(1);  // last hour: the safest default
    auto *from = new QDateTimeEdit(QDateTime::currentDateTime().addDays(-1), &dialog);
    auto *to = new QDateTimeEdit(QDateTime::currentDateTime(), &dialog);
    for (QDateTimeEdit *edit : {from, to}) {
        edit->setCalendarPopup(true);
        edit->setDisplayFormat(QStringLiteral("dd.MM.yyyy HH:mm"));
    }
    auto *summary = new QLabel(&dialog);
    form->addRow(QStringLiteral("Період"), combo);
    form->addRow(QStringLiteral("Від"), from);
    form->addRow(QStringLiteral("До"), to);
    form->addRow(summary);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    auto *confirm = buttons->addButton(QStringLiteral("Видалити"), QDialogButtonBox::AcceptRole);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    const auto update = [&] {
        const bool custom = combo->currentData().toInt() < 0;
        from->setEnabled(custom);
        to->setEnabled(custom);
        const qsizetype count = store_->countBetween(comboRange(combo, from, to));
        summary->setText(QStringLiteral("Буде видалено записів: %1").arg(count));
        confirm->setEnabled(count > 0);
    };
    connect(combo, &QComboBox::currentIndexChanged, &dialog, update);
    connect(from, &QDateTimeEdit::dateTimeChanged, &dialog, update);
    connect(to, &QDateTimeEdit::dateTimeChanged, &dialog, update);
    update();

    if (dialog.exec() != QDialog::Accepted) return;
    const TimeRange range = comboRange(combo, from, to);
    const qsizetype count = store_->countBetween(range);
    if (range.isUnbounded() || count > 200) {
        const auto answer = QMessageBox::question(this, windowTitle(),
            QStringLiteral("Видалити %1 записів історії безповоротно?").arg(count));
        if (answer != QMessageBox::Yes) return;
    }
    store_->removeBetween(range);
    if (range.isUnbounded()) {
        emit everythingCleared();
    } else {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        const qint64 fromMs = range.from.isNull() ? 0 : range.from.toMSecsSinceEpoch();
        const qint64 toMs = range.to.isNull() ? now : range.to.toMSecsSinceEpoch() - 1;  // `to` не включно
        emit periodCleared(fromMs, toMs);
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
    auto *historyPanel = new HistoryPanel(history, tabs);
    tabs->addTab(bookmarkPanel, QStringLiteral("Закладки"));
    tabs->addTab(historyPanel, QStringLiteral("Історія"));
    tabs->setCurrentIndex(initialTab);
    layout->addWidget(tabs);

    connect(bookmarkPanel, &RecordPanel::openRequested, this, &LibraryDialog::openRequested);
    connect(historyPanel, &HistoryPanel::openRequested, this, &LibraryDialog::openRequested);
    connect(historyPanel, &HistoryPanel::everythingCleared, this, &LibraryDialog::historyCleared);
    connect(historyPanel, &HistoryPanel::periodCleared, this, &LibraryDialog::historyPeriodCleared);
}

} // namespace dmu
