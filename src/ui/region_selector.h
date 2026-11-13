#pragma once

#include <QDialog>
#include <QPixmap>
#include <QPoint>
#include <QRect>

namespace dmu {

// Full-size overlay on top of the page showing a frozen screenshot: drag to
// select a rectangle, Enter / double click to confirm, Esc to cancel.
class RegionSelector final : public QDialog
{
    Q_OBJECT

public:
    RegionSelector(const QPixmap &shot, QWidget *parent = nullptr);

    // Cropped selection; null when cancelled.
    const QPixmap &selection() const { return selection_; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    QRect selectedRect() const;
    void confirm();

    QPixmap shot_;
    QPixmap selection_;
    QPoint start_;
    QPoint current_;
    bool dragging_{false};
};

} // namespace dmu
