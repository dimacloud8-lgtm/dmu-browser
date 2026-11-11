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

signals:
    void searchRequested(const QString &text);
    void translateRequested();

protected:
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    bool translateAvailable_{false};
};

} // namespace dmu
