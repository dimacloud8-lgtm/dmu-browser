#pragma once

#include <QDialog>

class QTableWidget;
class QLabel;

namespace dmu {

class ExtensionStore;

// Install / enable / remove content-script extensions and userscripts.
class ExtensionsDialog final : public QDialog
{
    Q_OBJECT

public:
    ExtensionsDialog(ExtensionStore *store, QWidget *parent = nullptr);

private:
    void refresh();
    void installFromFolder();
    void installFromFile();
    void removeSelected();
    bool confirmInstall(const QString &name, const QString &version, const QStringList &matches,
                        const QStringList &warnings);
    void reportError(const QString &message);

    ExtensionStore *store_;
    QTableWidget *table_{};
    bool refreshing_{false};
};

} // namespace dmu
