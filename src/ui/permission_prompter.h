#pragma once

#include <QObject>
#include <QUrl>
#include <QtGlobal>
#include <functional>

class QWebEnginePage;
class QCheckBox;
class QWidget;

namespace dmu {

class PermissionStore;

// Asks the user for site permissions (default: deny). An answer is remembered
// for the site only when the user ticks the box and a PermissionStore is set.
class PermissionPrompter final : public QObject
{
    Q_OBJECT

public:
    explicit PermissionPrompter(QWidget *dialogParent, QObject *parent = nullptr);

    void attach(QWebEnginePage *page);
    void setStore(PermissionStore *store) { store_ = store; }

private:
    void handle(const QUrl &origin, const QString &key, const QString &what,
                std::function<void(bool)> decide);
    void ask(const QUrl &origin, const QString &key, const QString &what,
             std::function<void(bool, bool, bool)> decide); // allow, remember, temporary (1 hour)

    QWidget *dialogParent_;
    PermissionStore *store_{};
};

} // namespace dmu
