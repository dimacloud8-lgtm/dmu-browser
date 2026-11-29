#include "tab_preview.h"

#include <QApplication>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QLabel>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>

namespace dmu {

QPoint previewPosition(const QRect &tab, const QSize &size, const QRect &available)
{
    int x = tab.center().x() - size.width() / 2;
    x = std::clamp(x, available.left(), std::max(available.left(), available.right() - size.width() + 1));
    int y = tab.bottom() + 6;
    if (y + size.height() > available.bottom() + 1) y = tab.top() - size.height() - 6;  // no room below: above the tab
    y = std::clamp(y, available.top(), std::max(available.top(), available.bottom() - size.height() + 1));
    return {x, y};
}

TabPreview::TabPreview(QWidget *parent) : QFrame(parent, Qt::ToolTip | Qt::FramelessWindowHint)
{
    setFrameShape(QFrame::StyledPanel);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(4);
    image_ = new QLabel(this);
    image_->setFixedSize(ThumbnailWidth, ThumbnailHeight);
    image_->setAlignment(Qt::AlignCenter);
    image_->setStyleSheet(QStringLiteral("background:rgba(128,128,128,40);"));
    title_ = new QLabel(this);
    title_->setFixedWidth(ThumbnailWidth);
    address_ = new QLabel(this);
    address_->setFixedWidth(ThumbnailWidth);
    QFont small = address_->font();
    small.setPointSizeF(small.pointSizeF() * 0.9);
    address_->setFont(small);
    address_->setEnabled(false);  // dimmed
    layout->addWidget(image_);
    layout->addWidget(title_);
    layout->addWidget(address_);
    hide();
}

void TabPreview::showFor(const QRect &tabGlobalRect, const QPixmap &thumbnail, const QString &title, const QString &address)
{
    image_->setVisible(!thumbnail.isNull());
    if (!thumbnail.isNull()) {
        image_->setPixmap(thumbnail.scaled(image_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    title_->setText(QFontMetrics(title_->font()).elidedText(title.isEmpty() ? address : title, Qt::ElideRight, ThumbnailWidth));
    address_->setText(QFontMetrics(address_->font()).elidedText(address, Qt::ElideMiddle, ThumbnailWidth));
    adjustSize();
    const QScreen *screen = QGuiApplication::screenAt(tabGlobalRect.center());
    if (!screen) screen = QGuiApplication::primaryScreen();
    move(previewPosition(tabGlobalRect, size(), screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720)));
    show();
    raise();
}

} // namespace dmu
