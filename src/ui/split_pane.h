#pragma once

#include "browser_tab.h"
#include "web_view.h"

#include <QWidget>
#include <functional>

class QLineEdit;
class QToolButton;
class QWebEngineView;

namespace dmu {

class WebView;

// Second page shown next to the tab's main page ("split screen"): a small
// toolbar (back, forward, reload, address, close) above its own web view.
class SplitPane final : public QWidget
{
    Q_OBJECT

public:
    SplitPane(const TabServices &services, std::function<QUrl(const QString &)> resolver,
              QWidget *parent = nullptr);

    WebView *view() const { return view_; }
    BrowserPage *page() const { return page_; }
    void load(const QUrl &url);
    QUrl url() const;
    void focusAddress();

signals:
    void closeRequested();
    void statusMessage(const QString &text);
    void pageVisited(const QUrl &url, const QString &title);
    void linkHovered(const QUrl &url);
    void linkDropped(const QUrl &url);

private:
    void submitAddress();
    void updateButtons();

    std::function<QUrl(const QString &)> resolver_;
    BrowserPage *page_{};
    WebView *view_{};
    QLineEdit *address_{};
    QToolButton *back_{};
    QToolButton *forward_{};
};

} // namespace dmu
