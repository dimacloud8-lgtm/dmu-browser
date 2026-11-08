#pragma once

#include <QMouseEvent>
#include <QTabBar>
#include <QTabWidget>

namespace dmu {

class TabBar final : public QTabBar
{
    Q_OBJECT

public:
    using QTabBar::QTabBar;

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::MiddleButton) {
            const int index = tabAt(event->position().toPoint());
            if (index >= 0) emit tabCloseRequested(index);
        }
        QTabBar::mouseReleaseEvent(event);
    }
};

// QTabWidget with middle-click close and movable, closable tabs.
class TabWidget final : public QTabWidget
{
    Q_OBJECT

public:
    explicit TabWidget(QWidget *parent = nullptr) : QTabWidget(parent)
    {
        setTabBar(new TabBar(this));
        setTabsClosable(true);
        setMovable(true);
        setDocumentMode(true);
        setElideMode(Qt::ElideRight);
    }
};

} // namespace dmu
