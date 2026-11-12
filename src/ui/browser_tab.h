#pragma once

#include "browser_page.h"

#include <QIcon>
#include <QUrl>
#include <QWidget>

class QLabel;
class QLineEdit;
class QProgressBar;
class QSplitter;
class QWebEngineProfile;
class QWebEngineView;

namespace dmu {

class PermissionPrompter;

struct TabServices {
    QWebEngineProfile *profile{};
    const Policy *policy{};
    PermissionPrompter *prompter{};
    BrowserPage::WindowFactory windowFactory;
    bool devToolsAllowed{true};
};

class BrowserTab final : public QWidget
{
    Q_OBJECT

public:
    explicit BrowserTab(const TabServices &services, QWidget *parent = nullptr);

    BrowserPage *page() const { return page_; }
    QWebEngineView *view() const { return view_; }

    void load(const QUrl &url);
    void showInternalHtml(const QString &html);

    QUrl url() const;
    QString title() const;
    bool isInternal() const;
    bool isLoading() const { return loading_; }

    void zoomBy(double delta);
    void resetZoom();
    void showFindBar();
    void toggleDevTools();
    void printToPdf(const QString &path);

signals:
    void titleChanged(const QString &title);
    void urlChanged(const QUrl &url);
    void iconChanged(const QIcon &icon);
    void loadStateChanged(bool loading);
    void navigationStateChanged();
    void pageVisited(const QUrl &url, const QString &title);
    void statusMessage(const QString &text);
    void fullScreenToggled(bool on);
    void zoomChanged(double factor);
    void httpsLoadFailed(const QUrl &url);
    void translationFailed(const QUrl &url, const QString &reason);
    void searchRequested(const QString &text);
    void translateRequested();

private:
    void buildFindBar(QWidget *container);
    void runFind(bool forward);

    BrowserPage *page_{};
    QWebEngineView *view_{};
    QWebEngineView *devToolsView_{};
    QSplitter *splitter_{};
    QProgressBar *progress_{};
    QWidget *findBar_{};
    QLineEdit *findInput_{};
    QLabel *findStatus_{};
    bool loading_{false};
    bool devToolsAllowed_{true};
};

} // namespace dmu
