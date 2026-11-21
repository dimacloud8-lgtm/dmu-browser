#pragma once

#include <QDialog>
#include <QUrl>

class QLineEdit;
class QTableWidget;
class QTreeWidget;
class QComboBox;
class QDateTimeEdit;

namespace dmu {

class UrlRecordStore;

// Searchable list over a UrlRecordStore (used for bookmarks and history).
class RecordPanel final : public QWidget
{
    Q_OBJECT

public:
    RecordPanel(UrlRecordStore *store, bool showTime, QWidget *parent = nullptr);

signals:
    void openRequested(const QUrl &url);

private:
    void refresh();
    QUrl selectedUrl() const;

    UrlRecordStore *store_;
    bool showTime_;
    QLineEdit *search_{};
    QTableWidget *table_{};
};

// History grouped by day with a period filter and deletion of selected rows
// or of a whole period (hour, day, month, custom range, everything).
class HistoryPanel final : public QWidget
{
    Q_OBJECT

public:
    explicit HistoryPanel(UrlRecordStore *store, QWidget *parent = nullptr);

signals:
    void openRequested(const QUrl &url);
    void everythingCleared();
    void periodCleared(qint64 fromMs, qint64 toMs);  // видалено період (мс від епохи, межі включно)  // видалено всю історію (період «усе»)

private:
    void refresh();
    QList<QUrl> selectedUrls() const;
    void deleteByPeriod();

    UrlRecordStore *store_;
    QLineEdit *search_{};
    QComboBox *period_{};
    QTreeWidget *tree_{};
};

class LibraryDialog final : public QDialog
{
    Q_OBJECT

public:
    LibraryDialog(UrlRecordStore *bookmarks, UrlRecordStore *history,
                  int initialTab, QWidget *parent = nullptr);

signals:
    void openRequested(const QUrl &url);
    void historyCleared();  // вся історія видалена: потрібно для Cloud Sync
    void historyPeriodCleared(qint64 fromMs, qint64 toMs);
};

} // namespace dmu
