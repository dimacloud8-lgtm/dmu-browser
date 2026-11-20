#pragma once

#include "core/downloads.h"

#include <QDialog>
#include <QList>

class QTableWidget;

namespace dmu {

class DownloadManager;

class DownloadsDialog final : public QDialog
{
    Q_OBJECT

public:
    explicit DownloadsDialog(DownloadManager *manager, QWidget *parent = nullptr);

private:
    // Рядок списку: завдання власного рушія або запис WebEngine (збереження сторінок, blob:).
    struct Row {
        bool engine{false};
        int legacyIndex{-1};
        dl::Task task;
        QString name;
    };

    void refresh();
    int selectedRow() const;
    QList<int> selectedRows() const;
    void togglePause();
    void cancelSelected();
    void removeSelected(bool deleteFiles);
    void openSelected(bool folder);
    void clearFinished();

    QList<Row> rows_;

    DownloadManager *manager_;
    QTableWidget *table_{};
};

} // namespace dmu
