#pragma once

#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QTabBar>
#include <QTabWidget>

namespace dmu {

class TabBar final : public QTabBar
{
    Q_OBJECT

public:
    using QTabBar::QTabBar;

signals:
    void contextMenuRequested(int index, const QPoint &globalPos);

protected:
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        const int index = tabAt(event->pos());
        if (index >= 0) emit contextMenuRequested(index, event->globalPos());
    }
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
        bar_ = new TabBar(this);
        setTabBar(bar_);
        connect(bar_, &TabBar::contextMenuRequested, this, &TabWidget::tabContextMenuRequested);
        setTabsClosable(true);
        setMovable(true);
        setDocumentMode(true);
        setElideMode(Qt::ElideRight);
    }

signals:
    void tabContextMenuRequested(int index, const QPoint &globalPos);

private:
    TabBar *bar_{};
};

} // namespace dmu
