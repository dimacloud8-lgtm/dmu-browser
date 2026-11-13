#pragma once

#include <QWebEngineView>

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

signals:
    void searchRequested(const QString &text);
    void translateRequested();
    void splitLinkRequested(const QUrl &url);

protected:
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    bool translateAvailable_{false};
    bool splitLinkAvailable_{false};
};

} // namespace dmu
