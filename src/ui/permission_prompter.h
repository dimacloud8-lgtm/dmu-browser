#pragma once

#include <QObject>
#include <QUrl>
#include <QtGlobal>
#include <functional>

class QWebEnginePage;
class QWidget;

namespace dmu {

// Asks the user for every site permission (default: deny). Decisions are
// per request and are never persisted.
class PermissionPrompter final : public QObject
{
    Q_OBJECT

public:
    explicit PermissionPrompter(QWidget *dialogParent, QObject *parent = nullptr);

    void attach(QWebEnginePage *page);

private:
    void ask(const QUrl &origin, const QString &what,
             std::function<void(bool)> decide);

    QWidget *dialogParent_;
};

} // namespace dmu
