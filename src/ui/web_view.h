#pragma once

#include <QUrl>
#include <QWebEngineView>
#include <functional>

class QMimeData;

namespace dmu {

// QWebEngineView whose context menu offers searching the selected text and
// translating the page on top of the standard Chromium entries.
class WebView final : public QWebEngineView
{
    Q_OBJECT

public:
    using QWebEngineView::QWebEngineView;

    void setTranslateAvailable(bool available) { translateAvailable_ = available; }
    void setSplitLinkAvailable(bool available) { splitLinkAvailable_ = available; }
    // Приймає посилання, перетягнуте з іншої панелі: предикат вирішує, чи адреса підходить.
    void setLinkDropAcceptor(std::function<bool(const QUrl &)> acceptor) { dropAcceptor_ = std::move(acceptor); }
    static QUrl dropUrl(const QMimeData *mime);

signals:
    void searchRequested(const QString &text);
    void translateRequested();
    void splitLinkRequested(const QUrl &url);
    void linkDropped(const QUrl &url);

protected:
    void contextMenuEvent(QContextMenuEvent *event) override;
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool translateAvailable_{false};
    bool splitLinkAvailable_{false};
    std::function<bool(const QUrl &)> dropAcceptor_;
};

} // namespace dmu
