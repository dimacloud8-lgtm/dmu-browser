#pragma once

#include <QDialog>

class QTableWidget;

namespace dmu {

class DownloadManager;

class DownloadsDialog final : public QDialog
{
    Q_OBJECT

public:
    explicit DownloadsDialog(DownloadManager *manager, QWidget *parent = nullptr);

private:
    void refresh();
    int selectedRow() const;
    void openSelected(bool folder);

    DownloadManager *manager_;
    QTableWidget *table_{};
};

} // namespace dmu
