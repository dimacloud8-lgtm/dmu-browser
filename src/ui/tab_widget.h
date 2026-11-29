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
    explicit TabBar(QWidget *parent = nullptr) : QTabBar(parent) { setMouseTracking(true); }

signals:
    void contextMenuRequested(int index, const QPoint &globalPos);
    // The tab under the mouse changed (-1: none); used for the preview of a tab.
    void hoverChanged(int index);

protected:
    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int index = tabAt(event->position().toPoint());
        if (index != hovered_) {
            hovered_ = index;
            emit hoverChanged(index);
        }
        QTabBar::mouseMoveEvent(event);
    }
    void leaveEvent(QEvent *event) override
    {
        if (hovered_ != -1) {
            hovered_ = -1;
            emit hoverChanged(-1);
        }
        QTabBar::leaveEvent(event);
    }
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

private:
    int hovered_{-1};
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
