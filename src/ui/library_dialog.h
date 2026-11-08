#pragma once

#include <QDialog>
#include <QUrl>

class QLineEdit;
class QTableWidget;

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

class LibraryDialog final : public QDialog
{
    Q_OBJECT

public:
    LibraryDialog(UrlRecordStore *bookmarks, UrlRecordStore *history,
                  int initialTab, QWidget *parent = nullptr);

signals:
    void openRequested(const QUrl &url);
};

} // namespace dmu
