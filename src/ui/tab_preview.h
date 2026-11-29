#pragma once

#include <QFrame>
#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QSize>

class QLabel;

namespace dmu {

// Where to put a preview of `size` for a tab whose rectangle (screen coordinates) is `tab`: centred under the tab,
// above it when there is no room below, and always inside `available`.
QPoint previewPosition(const QRect &tab, const QSize &size, const QRect &available);

// A small card with a thumbnail, the title and the address of a tab, shown without switching to it.
class TabPreview final : public QFrame
{
    Q_OBJECT

public:
    static constexpr int ThumbnailWidth = 280;
    static constexpr int ThumbnailHeight = 175;

    explicit TabPreview(QWidget *parent = nullptr);

    // `thumbnail` may be null (a tab that has not been seen yet): then only the text is shown.
    void showFor(const QRect &tabGlobalRect, const QPixmap &thumbnail, const QString &title, const QString &address);
    void dismiss() { hide(); }

private:
    QLabel *image_{};
    QLabel *title_{};
    QLabel *address_{};
};

} // namespace dmu
