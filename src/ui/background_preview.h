#pragma once

#include "theme.h"

#include <QImage>
#include <QMouseEvent>
#include <QMovie>
#include <QPainter>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>
#include <functional>
#include <memory>

namespace dmu {

// Live preview: the picture is drawn with the same rule as the start page. Dragging moves the focal point,
// the wheel zooms. Animated pictures play.
class BackgroundPreview final : public QWidget
{
public:
    explicit BackgroundPreview(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumSize(320, 200);
        setCursor(Qt::OpenHandCursor);
        setToolTip(QStringLiteral("Перетягніть, щоб зсунути; коліщатко — масштаб"));
    }

    std::function<void(int, int)> onPan;  // new posX, posY
    std::function<void(int)> onZoom;      // new zoom

    void setStill(const QImage &image) { still_ = image; movie_.reset(); update(); }
    void setAnimation(const QString &path)
    {
        movie_ = std::make_unique<QMovie>(path);
        connect(movie_.get(), &QMovie::frameChanged, this, [this] { update(); });
        movie_->start();
        still_ = QImage();
        update();
    }
    void setParams(const QString &fit, int zoom, int posX, int posY, int dim)
    {
        fit_ = fit; zoom_ = zoom; posX_ = posX; posY_ = posY; dim_ = dim;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const QImage frame = movie_ ? movie_->currentImage() : still_;
        QPainter painter(this);
        painter.drawImage(rect(), theme::renderBackground(frame, size(), fit_, zoom_, posX_, posY_));
        painter.fillRect(rect(), QColor(0, 0, 0, dim_ * 255 / 100));
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        dragFrom_ = event->position();
        dragging_ = true;
        setCursor(Qt::ClosedHandCursor);
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!dragging_ || !onPan) return;
        const QSizeF extra = overflow();
        const QPointF delta = event->position() - dragFrom_;
        dragFrom_ = event->position();
        int x = posX_, y = posY_;
        if (extra.width() > 1) x = std::clamp(int(std::lround(posX_ - delta.x() * 100.0 / extra.width())), 0, 100);
        if (extra.height() > 1) y = std::clamp(int(std::lround(posY_ - delta.y() * 100.0 / extra.height())), 0, 100);
        // the picture follows the cursor: dragging right reveals its left side, i.e. the focal point moves left
        onPan(x, y);
    }
    void mouseReleaseEvent(QMouseEvent *) override { dragging_ = false; setCursor(Qt::OpenHandCursor); }
    void wheelEvent(QWheelEvent *event) override
    {
        if (onZoom) onZoom(std::clamp(zoom_ + (event->angleDelta().y() > 0 ? 10 : -10), 100, 300));
        event->accept();
    }

private:
    // How far the scaled picture exceeds the preview (pixels); the focal point has no effect on an axis without overflow.
    QSizeF overflow() const
    {
        const QImage frame = movie_ ? movie_->currentImage() : still_;
        if (frame.isNull()) return {};
        const double tw = width(), th = height(), sw = frame.width(), sh = frame.height();
        double w = sw, h = sh;
        if (fit_ == QLatin1String("contain")) { const double k = std::min(tw / sw, th / sh); w = sw * k; h = sh * k; }
        else if (fit_ == QLatin1String("stretch")) { w = tw; h = th; }
        else if (fit_ != QLatin1String("center")) { const double k = std::max(tw / sw, th / sh); w = sw * k; h = sh * k; }
        w *= zoom_ / 100.0; h *= zoom_ / 100.0;
        return {w - tw, h - th};
    }

    QImage still_;
    std::unique_ptr<QMovie> movie_;
    QString fit_{QStringLiteral("cover")};
    int zoom_{100}, posX_{50}, posY_{50}, dim_{0};
    QPointF dragFrom_;
    bool dragging_{false};
};


} // namespace dmu
