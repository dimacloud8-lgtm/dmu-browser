#include "split_pane.h"

#include "permission_prompter.h"
#include "web_view.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWebEngineCertificateError>
#include <QWebEngineFullScreenRequest>
#include <QWebEngineHistory>
#include <QWebEngineProfile>

namespace dmu {

SplitPane::SplitPane(const TabServices &services, std::function<QUrl(const QString &)> resolver,
                     QWidget *parent)
    : QWidget(parent), resolver_(std::move(resolver))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *bar = new QFrame(this);
    bar->setFrameShape(QFrame::StyledPanel);
    auto *row = new QHBoxLayout(bar);
    row->setContentsMargins(4, 3, 4, 3);
    const auto makeButton = [bar](const QString &text, const QString &tip) {
        auto *button = new QToolButton(bar);
        button->setText(text);
        button->setToolTip(tip);
        button->setAutoRaise(true);
        return button;
    };
    back_ = makeButton(QStringLiteral("◀"), QStringLiteral("Назад"));
    forward_ = makeButton(QStringLiteral("▶"), QStringLiteral("Вперед"));
    auto *reload = makeButton(QStringLiteral("⟳"), QStringLiteral("Оновити"));
    auto *close = makeButton(QStringLiteral("✕"), QStringLiteral("Закрити розділений екран"));
    address_ = new QLineEdit(bar);
    address_->setPlaceholderText(QStringLiteral("Адреса або пошуковий запит"));
    address_->setClearButtonEnabled(true);
    for (QWidget *widget : {static_cast<QWidget *>(back_), static_cast<QWidget *>(forward_),
                            static_cast<QWidget *>(reload)}) {
        row->addWidget(widget);
    }
    row->addWidget(address_, 1);
    row->addWidget(close);
    layout->addWidget(bar);

    view_ = new WebView(this);
    page_ = new BrowserPage(services.profile, services.policy, view_);
    page_->setWindowFactory(services.windowFactory);
    page_->setStatsStore(services.stats);
    view_->setPage(page_);
    layout->addWidget(view_, 1);
    if (services.prompter) services.prompter->attach(page_);

    connect(back_, &QToolButton::clicked, view_, &QWebEngineView::back);
    connect(forward_, &QToolButton::clicked, view_, &QWebEngineView::forward);
    connect(reload, &QToolButton::clicked, view_, &QWebEngineView::reload);
    connect(close, &QToolButton::clicked, this, &SplitPane::closeRequested);
    connect(address_, &QLineEdit::returnPressed, this, &SplitPane::submitAddress);

    connect(view_, &QWebEngineView::urlChanged, this, [this](const QUrl &url) {
        if (!address_->hasFocus()) address_->setText(url.toDisplayString());
        updateButtons();
    });
    connect(view_, &QWebEngineView::loadFinished, this, [this](bool ok) {
        updateButtons();
        if (ok) emit pageVisited(view_->url(), view_->title());
    });
    connect(page_, &QWebEnginePage::fullScreenRequested, this,
            [](QWebEngineFullScreenRequest request) { request.reject(); });
    connect(page_, &QWebEnginePage::certificateError, this, [this](QWebEngineCertificateError error) {
        error.rejectCertificate();  // never bypassable
        emit statusMessage(QStringLiteral("Помилка сертифіката: %1 (%2)").arg(error.description(), error.url().host()));
    });
    connect(page_, &BrowserPage::navigationBlocked, this, [this](const QUrl &blocked) {
        emit statusMessage(QStringLiteral("Навігацію заблоковано: ") + blocked.toDisplayString());
    });
    connect(page_, &QWebEnginePage::linkHovered, this,
            [this](const QUrl &link) {
                emit linkHovered(link);
                emit statusMessage(link.toDisplayString());
            });
    connect(view_, &WebView::linkDropped, this, &SplitPane::linkDropped);
    updateButtons();
}

void SplitPane::load(const QUrl &url)
{
    if (url.isValid() && !url.isEmpty()) view_->load(url);
}

QUrl SplitPane::url() const { return view_->url(); }

void SplitPane::focusAddress()
{
    address_->setFocus();
    address_->selectAll();
}

void SplitPane::submitAddress()
{
    const QUrl target = resolver_ ? resolver_(address_->text()) : QUrl::fromUserInput(address_->text());
    if (target.isValid()) {
        load(target);
        view_->setFocus();
    }
}

void SplitPane::updateButtons()
{
    back_->setEnabled(view_->history()->canGoBack());
    forward_->setEnabled(view_->history()->canGoForward());
}

} // namespace dmu
