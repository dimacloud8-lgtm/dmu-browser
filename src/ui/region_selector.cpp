#include "region_selector.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

namespace dmu {

RegionSelector::RegionSelector(const QPixmap &shot, QWidget *parent)
    : QDialog(parent, Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint), shot_(shot)
{
    setAttribute(Qt::WA_DeleteOnClose, false);
    setCursor(Qt::CrossCursor);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    resize(shot.deviceIndependentSize().toSize());
}

QRect RegionSelector::selectedRect() const
{
    // Width/height are the drag distance (QRect(a, b) would include both end pixels).
    const QRect dragged(QPoint(qMin(start_.x(), current_.x()), qMin(start_.y(), current_.y())),
                        QSize(qAbs(current_.x() - start_.x()), qAbs(current_.y() - start_.y())));
    return dragged.intersected(rect());
}

void RegionSelector::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.drawPixmap(0, 0, shot_);
    const QRect selected = selectedRect();
    painter.fillRect(rect(), QColor(0, 0, 0, 120));
    if (!selected.isEmpty()) {
        painter.drawPixmap(selected, shot_, QRectF(selected.topLeft() * shot_.devicePixelRatio(),
                                                   selected.size() * shot_.devicePixelRatio()));
        painter.setPen(QPen(QColor(255, 255, 255), 1, Qt::DashLine));
        painter.drawRect(selected.adjusted(0, 0, -1, -1));
        painter.setPen(Qt::white);
        painter.drawText(selected.topLeft() + QPoint(4, -6),
                         QStringLiteral("%1 × %2").arg(selected.width()).arg(selected.height()));
    } else {
        painter.setPen(Qt::white);
        painter.drawText(rect().adjusted(0, 0, 0, -rect().height() / 2), Qt::AlignCenter,
                         QStringLiteral("Виділіть область мишею · Enter — зберегти · Esc — скасувати"));
    }
}

void RegionSelector::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return;
    dragging_ = true;
    start_ = current_ = event->position().toPoint();
    update();
}

void RegionSelector::mouseMoveEvent(QMouseEvent *event)
{
    if (!dragging_) return;
    current_ = event->position().toPoint();
    update();
}

void RegionSelector::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || !dragging_) return;
    dragging_ = false;
    current_ = event->position().toPoint();
    update();
}

void RegionSelector::mouseDoubleClickEvent(QMouseEvent *) { confirm(); }

void RegionSelector::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) confirm();
    else if (event->key() == Qt::Key_Escape) reject();
}

void RegionSelector::confirm()
{
    const QRect selected = selectedRect();
    if (selected.width() < 4 || selected.height() < 4) return;  // ignore accidental clicks
    const qreal ratio = shot_.devicePixelRatio();
    selection_ = shot_.copy(QRect(selected.topLeft() * ratio, selected.size() * ratio));
    accept();
}

} // namespace dmu
