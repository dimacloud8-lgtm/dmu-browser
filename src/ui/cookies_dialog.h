#pragma once

#include <QDialog>
#include <QList>
#include <QMap>
#include <QNetworkCookie>
#include <QObject>
#include <QPair>

class QComboBox;
class QLabel;
class QLineEdit;
class QTreeWidget;
class QWebEngineCookieStore;

namespace dmu {

// Live list of the profile's cookies, grouped by site.
class CookieList final : public QObject
{
    Q_OBJECT

public:
    explicit CookieList(QWebEngineCookieStore *store, QObject *parent = nullptr);

    void reload();
    const QList<QNetworkCookie> &cookies() const { return cookies_; }
    QMap<QString, QList<QNetworkCookie>> bySite() const;

    // "www.example.com" / ".example.com" -> "example.com" (last two labels; a
    // small list of public suffixes such as co.uk keeps three).
    static QString siteOf(const QNetworkCookie &cookie);

    int removeSite(const QString &site);
    int removeAll();

signals:
    void changed();

private:
    static bool sameCookie(const QNetworkCookie &a, const QNetworkCookie &b);

    QWebEngineCookieStore *store_;
    QList<QNetworkCookie> cookies_;
};

// Cookies per site with search and deletion (values are never shown).
class CookiesDialog final : public QDialog
{
    Q_OBJECT

public:
    CookiesDialog(CookieList *list, QWidget *parent = nullptr);
    // Several profiles (main + containers): a selector switches between their cookies.
    CookiesDialog(const QList<QPair<QString, CookieList *>> &sources, QWidget *parent = nullptr);

private:
    void refresh();
    void select(int index);

    QList<QPair<QString, CookieList *>> sources_;
    QComboBox *source_{};
    QLabel *summary_{};
    QMetaObject::Connection listConnection_;
    CookieList *list_;
    QLineEdit *search_{};
    QTreeWidget *tree_{};
};

} // namespace dmu
