#include "web_view.h"

#include <QChildEvent>
#include <QContextMenuEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QMenu>
#include <QWebEngineContextMenuRequest>

namespace dmu {

QUrl WebView::dropUrl(const QMimeData *mime)
{
    if (!mime) return {};
    QUrl url;
    if (mime->hasUrls() && !mime->urls().isEmpty()) url = mime->urls().first();
    else if (mime->hasText()) url = QUrl(mime->text().trimmed(), QUrl::StrictMode);
    const QString scheme = url.scheme();
    return (scheme == QLatin1String("http") || scheme == QLatin1String("https")) ? url : QUrl();
}

// Chromium отримує події перетягування в дочірньому віджеті рендерера, тому фільтр ставиться на нього.
bool WebView::event(QEvent *event)
{
    if (event->type() == QEvent::ChildAdded) {
        if (auto *widget = qobject_cast<QWidget *>(static_cast<QChildEvent *>(event)->child())) widget->installEventFilter(this);
    }
    return QWebEngineView::event(event);
}

void WebView::setMouseGesturesEnabled(bool on)
{
    mouseGestures_ = on;
    if (!on) tracker_.cancel();
}

bool WebView::eventFilter(QObject *watched, QEvent *event)
{
    // Right button + drag. The press and moves still reach the page; only a completed, bound gesture swallows the context menu.
    if (mouseGestures_) {
        switch (event->type()) {
        case QEvent::MouseButtonPress: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::RightButton) {
                suppressContextMenu_ = false;
                tracker_.begin(mouse->globalPosition().toPoint());
            } else {
                tracker_.cancel();  // another button pressed: not a gesture
            }
            break;
        }
        case QEvent::MouseMove: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (tracker_.active()) {
                if (mouse->buttons().testFlag(Qt::RightButton)) tracker_.move(mouse->globalPosition().toPoint());
                else tracker_.cancel();
            }
            break;
        }
        case QEvent::MouseButtonRelease: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::RightButton && tracker_.active()) {
                const QString path = tracker_.finish();
                if (!path.isEmpty() && mousegesture::actionFor(path) != mousegesture::Action::None) {
                    suppressContextMenu_ = true;
                    emit mouseGestureRequested(path);
                }
            }
            break;
        }
        default: break;
        }
    }
    if (!dropAcceptor_) return QWebEngineView::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::DragEnter:
    case QEvent::DragMove: {
        auto *drag = static_cast<QDropEvent *>(event);
        const QUrl url = dropUrl(drag->mimeData());
        if (!url.isEmpty() && dropAcceptor_(url)) {
            drag->setDropAction(Qt::CopyAction);
            drag->accept();
            return true;
        }
        break;
    }
    case QEvent::Drop: {
        auto *drop = static_cast<QDropEvent *>(event);
        const QUrl url = dropUrl(drop->mimeData());
        if (!url.isEmpty() && dropAcceptor_(url)) {
            drop->setDropAction(Qt::CopyAction);
            drop->accept();
            emit linkDropped(url);
            return true;
        }
        break;
    }
    default: break;
    }
    return QWebEngineView::eventFilter(watched, event);
}

void WebView::contextMenuEvent(QContextMenuEvent *event)
{
    if (suppressContextMenu_) {
        suppressContextMenu_ = false;
        event->accept();
        return;
    }
    QMenu *menu = createStandardContextMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);

    QAction *first = menu->actions().isEmpty() ? nullptr : menu->actions().first();
    const QString selected = selectedText().simplified();
    if (!selected.isEmpty()) {
        const QString shown = selected.size() > 40 ? selected.left(40) + QStringLiteral("…") : selected;
        auto *search = new QAction(QStringLiteral("Шукати «%1»").arg(shown), menu);
        connect(search, &QAction::triggered, this, [this, selected] { emit searchRequested(selected); });
        menu->insertAction(first, search);
        menu->insertSeparator(first);
    }
    if (splitLinkAvailable_) {
        const QWebEngineContextMenuRequest *request = lastContextMenuRequest();
        const QUrl link = request ? request->linkUrl() : QUrl();
        const QString scheme = link.scheme().toLower();
        if (scheme == QLatin1String("http") || scheme == QLatin1String("https")) {
            auto *split = new QAction(QStringLiteral("Відкрити посилання в розділеному екрані"), menu);
            connect(split, &QAction::triggered, this, [this, link] { emit splitLinkRequested(link); });
            QAction *anchor = menu->actions().isEmpty() ? nullptr : menu->actions().first();
            menu->insertAction(anchor, split);
        }
    }
    if (translateAvailable_) {
        auto *translate = new QAction(QStringLiteral("Перекласти сторінку"), menu);
        connect(translate, &QAction::triggered, this, &WebView::translateRequested);
        menu->addSeparator();
        menu->addAction(translate);
    }
    menu->popup(event->globalPos());
}

} // namespace dmu
