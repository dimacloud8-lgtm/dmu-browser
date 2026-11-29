#include "cookies_dialog.h"

#include <QComboBox>

#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWebEngineCookieStore>

namespace dmu {

CookieList::CookieList(QWebEngineCookieStore *store, QObject *parent)
    : QObject(parent), store_(store)
{
    connect(store_, &QWebEngineCookieStore::cookieAdded, this, [this](const QNetworkCookie &cookie) {
        for (QNetworkCookie &existing : cookies_) {
            if (sameCookie(existing, cookie)) {
                existing = cookie;
                emit changed();
                return;
            }
        }
        cookies_.append(cookie);
        emit changed();
    });
    connect(store_, &QWebEngineCookieStore::cookieRemoved, this, [this](const QNetworkCookie &cookie) {
        const qsizetype removed = cookies_.removeIf(
            [&cookie](const QNetworkCookie &existing) { return sameCookie(existing, cookie); });
        if (removed > 0) emit changed();
    });
    reload();
}

bool CookieList::sameCookie(const QNetworkCookie &a, const QNetworkCookie &b)
{
    return a.name() == b.name() && a.domain() == b.domain() && a.path() == b.path();
}

void CookieList::reload()
{
    cookies_.clear();
    store_->loadAllCookies();  // answered with cookieAdded for every stored cookie
    emit changed();
}

QString CookieList::siteOf(const QNetworkCookie &cookie)
{
    QString domain = cookie.domain().toLower();
    while (domain.startsWith(QLatin1Char('.'))) domain.remove(0, 1);
    const QStringList labels = domain.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    if (labels.size() <= 2) return domain;

    static const QStringList secondLevel{"co", "com", "org", "net", "gov", "edu", "ac"};
    const bool threeLabels = labels.last().size() == 2 && secondLevel.contains(labels.at(labels.size() - 2));
    const int keep = threeLabels ? 3 : 2;
    return labels.mid(labels.size() - keep).join(QLatin1Char('.'));
}

QMap<QString, QList<QNetworkCookie>> CookieList::bySite() const
{
    QMap<QString, QList<QNetworkCookie>> sites;
    for (const QNetworkCookie &cookie : cookies_) sites[siteOf(cookie)].append(cookie);
    return sites;
}

int CookieList::removeSite(const QString &site)
{
    const QList<QNetworkCookie> doomed = bySite().value(site);
    for (const QNetworkCookie &cookie : doomed) store_->deleteCookie(cookie);
    return static_cast<int>(doomed.size());
}

int CookieList::removeAll()
{
    const int count = static_cast<int>(cookies_.size());
    store_->deleteAllCookies();
    return count;
}

CookiesDialog::CookiesDialog(CookieList *list, QWidget *parent)
    : CookiesDialog(QList<QPair<QString, CookieList *>>{{QString(), list}}, parent)
{
}

CookiesDialog::CookiesDialog(const QList<QPair<QString, CookieList *>> &sources, QWidget *parent)
    : QDialog(parent), sources_(sources), list_(sources.first().second)
{
    setWindowTitle(QStringLiteral("Cookie та дані сайтів"));
    resize(720, 520);
    auto *layout = new QVBoxLayout(this);

    if (sources_.size() > 1) {
        source_ = new QComboBox(this);
        for (const auto &source : std::as_const(sources_)) source_->addItem(source.first);
        layout->addWidget(source_);
    }
    search_ = new QLineEdit(this);
    search_->setPlaceholderText(QStringLiteral("Пошук сайту"));
    search_->setClearButtonEnabled(true);
    layout->addWidget(search_);

    tree_ = new QTreeWidget(this);
    tree_->setColumnCount(3);
    tree_->setHeaderLabels({QStringLiteral("Сайт / cookie"), QStringLiteral("Шлях · прапорці"),
                            QStringLiteral("Діє до")});
    tree_->setColumnWidth(0, 280);
    tree_->setColumnWidth(1, 220);
    tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(tree_, 1);

    summary_ = new QLabel(this);
    layout->addWidget(summary_);
    auto *note = new QLabel(QStringLiteral(
        "Показано cookie, які сайти встановили в цьому сеансі (Qt не віддає cookie з минулих сеансів). "
        "«Видалити всі» очищає й старі cookie."), this);
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral("opacity:0.7;font-size:11px"));
    layout->addWidget(note);
    auto *buttons = new QHBoxLayout;
    auto *removeSelected = new QPushButton(QStringLiteral("Видалити вибране"), this);
    auto *removeAll = new QPushButton(QStringLiteral("Видалити всі"), this);
    buttons->addWidget(removeSelected);
    buttons->addStretch(1);
    buttons->addWidget(removeAll);
    layout->addLayout(buttons);

    connect(search_, &QLineEdit::textChanged, this, &CookiesDialog::refresh);
    if (source_) connect(source_, &QComboBox::currentIndexChanged, this, &CookiesDialog::select);
    connect(removeSelected, &QPushButton::clicked, this, [this] {
        for (QTreeWidgetItem *item : tree_->selectedItems()) {
            if (!item->parent()) list_->removeSite(item->data(0, Qt::UserRole).toString());
        }
    });
    connect(removeAll, &QPushButton::clicked, this, [this] {
        if (list_->cookies().isEmpty()) return;
        const auto answer = QMessageBox::question(this, windowTitle(),
            QStringLiteral("Видалити всі cookie (%1)? Вас буде вилучено з акаунтів сайтів.").arg(list_->cookies().size()));
        if (answer == QMessageBox::Yes) list_->removeAll();
    });
    select(0);
}

// Shows the cookies of one profile and follows its changes.
void CookiesDialog::select(int index)
{
    if (index < 0 || index >= sources_.size()) return;
    disconnect(listConnection_);
    list_ = sources_.at(index).second;
    const auto update = [this] {
        summary_->setText(QStringLiteral("Усього cookie: %1 · сайтів: %2").arg(list_->cookies().size()).arg(list_->bySite().size()));
        refresh();
    };
    listConnection_ = connect(list_, &CookieList::changed, this, update);
    update();
}

void CookiesDialog::refresh()
{
    const QString filter = search_->text().trimmed().toLower();
    tree_->clear();
    const auto sites = list_->bySite();
    for (auto it = sites.cbegin(); it != sites.cend(); ++it) {
        if (!filter.isEmpty() && !it.key().contains(filter)) continue;
        auto *site = new QTreeWidgetItem(tree_, {QStringLiteral("%1  (%2)").arg(it.key()).arg(it.value().size())});
        site->setData(0, Qt::UserRole, it.key());
        QFont bold = site->font(0);
        bold.setBold(true);
        site->setFont(0, bold);
        for (const QNetworkCookie &cookie : it.value()) {
            QStringList flags;
            if (cookie.isSecure()) flags << QStringLiteral("Secure");
            if (cookie.isHttpOnly()) flags << QStringLiteral("HttpOnly");
            new QTreeWidgetItem(site, {
                QString::fromUtf8(cookie.name()),
                cookie.path() + (flags.isEmpty() ? QString() : QStringLiteral(" · ") + flags.join(QStringLiteral(", "))),
                cookie.isSessionCookie() ? QStringLiteral("до закриття") : QLocale().toString(cookie.expirationDate(), QLocale::ShortFormat)});
        }
    }
}

} // namespace dmu
