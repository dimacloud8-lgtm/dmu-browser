#pragma once

#include <QDialog>

class QTableWidget;

namespace dmu {

class PermissionStore;

// Remembered site permissions: review and revoke them.
class PermissionsDialog final : public QDialog
{
    Q_OBJECT

public:
    explicit PermissionsDialog(PermissionStore *store, QWidget *parent = nullptr);

private:
    void refresh();

    PermissionStore *store_;
    QTableWidget *table_{};
};

} // namespace dmu
