#pragma once

#include <QDialog>
#include <QUrl>

class QComboBox;
class QLabel;
class QTableWidget;

namespace dmu {

class PermissionStore;
namespace privacy { class PrivacyStatsStore; }

// Privacy dashboard: blocked ads / trackers, third-party cookie hosts, fingerprinting attempts,
// day / month statistics, per-site score and a 14-day chart.
class PrivacyDashboardDialog final : public QDialog
{
    Q_OBJECT

public:
    PrivacyDashboardDialog(privacy::PrivacyStatsStore *stats, const PermissionStore *permissions,
                           const QUrl &currentUrl, QWidget *parent = nullptr);

private:
    void refresh();

    privacy::PrivacyStatsStore *stats_;
    const PermissionStore *permissions_;
    QUrl currentUrl_;
    QComboBox *range_{};
    QLabel *summary_{};
    QWidget *chart_{};
    QLabel *current_{};
    QTableWidget *table_{};
};

} // namespace dmu
