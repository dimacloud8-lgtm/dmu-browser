#pragma once

#include "privacy/list_subscriptions.h"

#include <QDialog>

class QComboBox;
class QListWidget;

namespace dmu {

// Which filter lists are kept up to date automatically. Works on a copy; the window takes the result on "OK".
class SubscriptionsDialog final : public QDialog
{
    Q_OBJECT

public:
    explicit SubscriptionsDialog(const privacy::SubscriptionStore &store, QWidget *parent = nullptr);

    const privacy::SubscriptionStore &result() const { return store_; }
    bool updateNowRequested() const { return updateNow_; }

private:
    void rebuild();
    void addCustom();

    privacy::SubscriptionStore store_;
    QListWidget *list_{};
    QComboBox *interval_{};
    bool updateNow_{false};
};

} // namespace dmu
