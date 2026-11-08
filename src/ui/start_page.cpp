#include "start_page.h"

#include "core/app_info.h"
#include "core/url_utils.h"

#include <QUrlQuery>
#include <QPair>

namespace dmu {

namespace {
struct SearchForm {
    QString action;
    QString field;
    QList<QPair<QString, QString>> hidden;
};

// Splits "https://host/path?q={query}&x=1" into a GET form description.
SearchForm parseSearchTemplate(const QString &searchTemplate)
{
    const QString marker = QStringLiteral("DMUQUERYMARKER");
    const QString effective = url::isValidSearchTemplate(searchTemplate)
        ? searchTemplate : url::DefaultSearchTemplate;
    QUrl base(QString(effective).replace(QStringLiteral("{query}"), marker));

    SearchForm form;
    const QUrlQuery query(base);
    for (const auto &item : query.queryItems(QUrl::FullyDecoded)) {
        if (item.second == marker) form.field = item.first;
        else form.hidden.append(item);
    }
    base.setQuery(QString());
    form.action = base.toString();
    if (form.field.isEmpty()) form.field = QStringLiteral("q");
    return form;
}

QString escape(const QString &value) { return value.toHtmlEscaped(); }
} // namespace

QString buildStartPageHtml(const StartPageModel &model)
{
    const SearchForm form = parseSearchTemplate(model.searchTemplate);

    QString hidden;
    for (const auto &[name, value] : form.hidden) {
        hidden += QStringLiteral("<input type=hidden name=\"%1\" value=\"%2\">")
                      .arg(escape(name), escape(value));
    }

    QString tiles;
    for (const auto &[title, url] : model.shortcuts) {
        tiles += QStringLiteral("<a class=tile href=\"%1\"><b>%2</b><span>%3</span></a>")
                     .arg(escape(url.toString(QUrl::FullyEncoded)),
                          escape(title.isEmpty() ? url.host() : title.left(40)),
                          escape(url.host()));
    }

    const QString badge = model.modeLabel.isEmpty()
        ? QString()
        : QStringLiteral("<div class=badge>%1</div>").arg(escape(model.modeLabel));

    return QStringLiteral(R"(<!doctype html><html lang="uk"><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; form-action https:">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DMU</title>
<style>
:root{color-scheme:light dark;--bg:#f5f6f8;--fg:#1b1d21;--card:#fff;--line:#d9dce2;--accent:#2f6df6}
@media(prefers-color-scheme:dark){:root{--bg:#16181c;--fg:#e8eaed;--card:#22252b;--line:#363a42;--accent:#6b9bff}}
body{margin:0;background:var(--bg);color:var(--fg);font:16px/1.4 system-ui,"Segoe UI",sans-serif;
display:flex;flex-direction:column;align-items:center;min-height:100vh}
main{width:min(720px,92vw);margin-top:18vh}
h1{font-size:44px;letter-spacing:.08em;margin:0 0 24px;text-align:center}
form{display:flex;gap:8px}
input[type=search]{flex:1;padding:14px 18px;border-radius:28px;border:1px solid var(--line);
background:var(--card);color:var(--fg);font-size:17px;outline:none}
input[type=search]:focus{border-color:var(--accent)}
button{padding:0 22px;border-radius:28px;border:0;background:var(--accent);color:#fff;font-size:16px}
.tiles{display:grid;grid-template-columns:repeat(auto-fill,minmax(150px,1fr));gap:12px;margin-top:36px}
.tile{display:flex;flex-direction:column;padding:14px;border-radius:12px;background:var(--card);
border:1px solid var(--line);color:inherit;text-decoration:none}
.tile b{font-weight:600;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.tile span{font-size:13px;opacity:.65;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
footer{margin:auto 0 18px;padding-top:40px;font-size:12px;opacity:.55;text-align:center}
.badge{margin:0 auto 18px;width:fit-content;padding:4px 14px;border-radius:14px;background:var(--accent);color:#fff;font-size:13px}
</style>
<main>%1<h1>DMU</h1>
<form action="%2" method="get">%3<input type="search" name="%4" placeholder="Пошук або адреса" autofocus autocomplete="off"><button>Знайти</button></form>
<div class="tiles">%5</div></main>
<footer>DMU Browser %6 · %7</footer></html>)")
        .arg(badge, escape(form.action), hidden, escape(form.field), tiles)
        .arg(escape(appVersion()), escape(authorLine()));
}

} // namespace dmu
