#include "web_view.h"

#include <QContextMenuEvent>
#include <QMenu>
#include <QWebEngineContextMenuRequest>

namespace dmu {

void WebView::contextMenuEvent(QContextMenuEvent *event)
{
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
