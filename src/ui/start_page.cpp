#include "start_page.h"

#include "core/app_info.h"
#include "core/url_utils.h"

#include <QColor>
#include <QRegularExpression>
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


// ---- animated backgrounds: pure CSS (no script), so the strict CSP stays as it is.
bool isKnownAnimation(const QString &id)
{
    static const QStringList known{QStringLiteral("anim_aurora"), QStringLiteral("anim_stars"),
                                   QStringLiteral("anim_grid"), QStringLiteral("anim_waves")};
    return known.contains(id);
}

// Deterministic scatter of dots as a box-shadow list; the second copy sits one screen lower
// so a translateY(-100vh) loop is seamless.
QString starShadows(int count, quint32 seed, const QString &color)
{
    QStringList parts;
    quint32 state = seed;
    const auto next = [&state] { state = state * 1664525u + 1013904223u; return (state >> 8) % 1000; };
    for (int i = 0; i < count; ++i) {
        const quint32 x = next() / 10, y = next() / 10;
        parts << QStringLiteral("%1vw %2vh %3").arg(x).arg(y).arg(color);
        parts << QStringLiteral("%1vw %2vh %3").arg(x).arg(y + 100).arg(color);
    }
    return parts.join(QLatin1Char(','));
}

QString animationMarkup(const QString &id)
{
    if (!isKnownAnimation(id)) return {};
    QString inner;
    if (id == QLatin1String("anim_aurora")) inner = QStringLiteral("<i></i><i></i><i></i>");
    else if (id == QLatin1String("anim_stars")) inner = QStringLiteral("<i></i><i></i><i></i>");
    else if (id == QLatin1String("anim_grid")) inner = QStringLiteral("<i class=sky><b></b></i><i class=floor></i>");
    else inner = QStringLiteral("<i></i><i></i><i></i><i></i>");
    return QStringLiteral("<div class=\"bg %1\">%2</div><div class=veil></div>").arg(id.mid(5), inner);
}

QString waveTile(const QString &rgba)
{
    return QStringLiteral(
        "url(\"data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 1200 120' "
        "preserveAspectRatio='none'%3E%3Cpath d='M0 60C150 0 450 0 600 60S1050 120 1200 60V120H0Z' fill='%1'/%3E%3C/svg%3E\")")
        .arg(rgba);
}

QString animationCss(const QString &id, double dim)
{
    if (!isKnownAnimation(id)) return {};
    QString css = QStringLiteral(
        ".bg,.veil{position:fixed;inset:0;z-index:-1;overflow:hidden;pointer-events:none}"
        ".bg i{position:absolute;display:block}"
        ".veil{background:rgba(0,0,0,%1)}"
        "h1,footer{color:#fff;opacity:.95;text-shadow:0 1px 8px rgba(0,0,0,.65)}"
        ".tile,input[type=search]{background:rgba(20,22,26,.72);color:#e8eaed}"
        "@media(prefers-reduced-motion:reduce){.bg,.bg *{animation:none!important}}")
        .arg(QString::number(dim, 'f', 2));
    if (id == QLatin1String("anim_aurora")) {
        css += QStringLiteral(
            ".aurora{background:linear-gradient(#050b1a,#0a1f2e)}"
            ".aurora i{left:-20%;width:140%;height:45%;border-radius:50%;filter:blur(48px);opacity:.75}"
            ".aurora i:nth-child(1){top:6%;background:rgba(29,233,182,.75);animation:dmuDriftA 14s ease-in-out infinite alternate}"
            ".aurora i:nth-child(2){top:24%;background:rgba(124,77,255,.65);animation:dmuDriftB 19s ease-in-out infinite alternate}"
            ".aurora i:nth-child(3){top:44%;background:rgba(0,176,255,.55);animation:dmuDriftA 23s ease-in-out infinite alternate-reverse}"
            "@keyframes dmuDriftA{from{transform:translateX(-9%) scaleY(.8)}to{transform:translateX(9%) scaleY(1.25)}}"
            "@keyframes dmuDriftB{from{transform:translateX(8%) rotate(-3deg)}to{transform:translateX(-8%) rotate(3deg) scaleY(1.15)}}");
    } else if (id == QLatin1String("anim_stars")) {
        css += QStringLiteral(
            ".stars{background:radial-gradient(ellipse at bottom,#0d1b2a,#020409)}"
            ".stars i{left:0;top:0;border-radius:50%;background:transparent}"
            ".stars i:nth-child(1){width:1px;height:1px;box-shadow:%1;animation:dmuFall 140s linear infinite}"
            ".stars i:nth-child(2){width:2px;height:2px;box-shadow:%2;animation:dmuFall 90s linear infinite}"
            ".stars i:nth-child(3){width:3px;height:3px;box-shadow:%3;animation:dmuFall 55s linear infinite,dmuTwinkle 4s ease-in-out infinite alternate}"
            "@keyframes dmuFall{to{transform:translateY(-100vh)}}"
            "@keyframes dmuTwinkle{from{opacity:.45}to{opacity:1}}")
            .arg(starShadows(70, 11, QStringLiteral("rgba(255,255,255,.6)")),
                 starShadows(40, 23, QStringLiteral("rgba(190,215,255,.85)")),
                 starShadows(14, 37, QStringLiteral("rgba(255,255,255,1)")));
    } else if (id == QLatin1String("anim_grid")) {
        css += QStringLiteral(
            ".grid{background:#0b0018}"
            ".grid .sky{left:0;top:0;width:100%;height:56%;overflow:hidden;background:linear-gradient(#14002b,#3a0850)}"
            ".grid .sky b{position:absolute;left:50%;bottom:-6vmin;width:34vmin;height:34vmin;margin-left:-17vmin;border-radius:50%;"
            "background:linear-gradient(#ffd54f,#ff3ea5 60%,#7c1fa6);box-shadow:0 0 9vmin rgba(255,62,165,.6);animation:dmuPulse 6s ease-in-out infinite alternate}"
            ".grid .floor{left:-60%;top:56%;width:220%;height:60%;transform-origin:50% 0;transform:perspective(42vh) rotateX(64deg);"
            "background:linear-gradient(rgba(25,211,243,.85) 2px,transparent 2px) 0 0/100% 9vh,linear-gradient(90deg,rgba(25,211,243,.85) 2px,transparent 2px) 0 0/9vw 100%;"
            "animation:dmuGrid 1.8s linear infinite}"
            "@keyframes dmuGrid{from{background-position:0 0,0 0}to{background-position:0 9vh,0 0}}"
            "@keyframes dmuPulse{from{filter:brightness(.9)}to{filter:brightness(1.15)}}");
    } else if (id == QLatin1String("anim_waves")) {
        css += QStringLiteral(
            ".waves{background:linear-gradient(#031b34,#063b63)}"
            ".waves i{left:0;width:100%;background-repeat:repeat-x;background-size:100vw 100%}"
            ".waves i:nth-child(1){bottom:0;height:46%;background-image:%1;animation:dmuWave 26s linear infinite}"
            ".waves i:nth-child(2){bottom:0;height:38%;background-image:%2;animation:dmuWave 18s linear infinite reverse}"
            ".waves i:nth-child(3){bottom:0;height:30%;background-image:%3;animation:dmuWave 13s linear infinite}"
            ".waves i:nth-child(4){bottom:0;height:20%;background-image:%4;animation:dmuWave 9s linear infinite reverse}"
            "@keyframes dmuWave{from{background-position-x:0}to{background-position-x:100vw}}")
            .arg(waveTile(QStringLiteral("rgba(0,120,200,0.35)")), waveTile(QStringLiteral("rgba(0,176,255,0.30)")),
                 waveTile(QStringLiteral("rgba(29,233,182,0.28)")), waveTile(QStringLiteral("rgba(180,240,255,0.22)")));
    }
    return css;
}

// Extra CSS for the chosen appearance. Only validated values reach the page.
QString themeCss(const StartPageModel &model)
{
    static const QRegularExpression hexColor(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    static const QRegularExpression dataUrl(
        QStringLiteral("^data:image/(?:jpeg|png|gif|webp);base64,[A-Za-z0-9+/]+={0,2}$"));

    QString css;
    if (model.explicitScheme) {
        css += model.dark
            ? QStringLiteral(":root{color-scheme:dark;--bg:#16181c;--fg:#e8eaed;--card:#22252b;--line:#363a42}")
            : QStringLiteral(":root{color-scheme:light;--bg:#f5f6f8;--fg:#1b1d21;--card:#fff;--line:#d9dce2}");
    }
    if (hexColor.match(model.accent).hasMatch()) {
        const QColor accent(model.accent);
        const bool lightAccent = (0.2126 * accent.redF() + 0.7152 * accent.greenF() + 0.0722 * accent.blueF()) > 0.6;
        css += QStringLiteral(":root{--accent:%1}button,.badge{color:%2}")
                   .arg(accent.name(), lightAccent ? QStringLiteral("#000") : QStringLiteral("#fff"));
    }
    if (isKnownAnimation(model.animation)) {
        css += animationCss(model.animation, qBound(0, model.backgroundDim, 80) / 100.0);
    } else if (dataUrl.match(model.backgroundDataUrl).hasMatch()) {
        const bool darkCards = model.explicitScheme && model.dark;
        const double dim = qBound(0, model.backgroundDim, 80) / 100.0;
        const QString veilColor = model.backgroundLight ? QStringLiteral("255,255,255") : QStringLiteral("0,0,0");
        const QString veil = QStringLiteral("rgba(%1,%2)").arg(veilColor, QString::number(model.backgroundLight ? dim * 0.5 : dim, 'f', 2));
        const QString heading = model.backgroundLight
            ? QStringLiteral("h1,footer{color:#14161a;opacity:.95;text-shadow:0 1px 8px rgba(255,255,255,.7)}")
            : QStringLiteral("h1,footer{color:#fff;opacity:.95;text-shadow:0 1px 8px rgba(0,0,0,.65)}");
        // The picture lives on a fixed layer behind the page, so zoom, focal point and blur never touch the content.
        static const QStringList fitModes{QStringLiteral("cover"), QStringLiteral("contain"), QStringLiteral("stretch"),
                                          QStringLiteral("center")};
        const QString fit = fitModes.contains(model.backgroundFit) ? model.backgroundFit : QStringLiteral("cover");
        const QString size = fit == QLatin1String("stretch") ? QStringLiteral("100% 100%")
            : fit == QLatin1String("center") ? QStringLiteral("auto") : fit;
        const int posX = qBound(0, model.backgroundPosX, 100);
        const int posY = qBound(0, model.backgroundPosY, 100);
        const int blur = qBound(0, model.backgroundBlur, 20);
        // Blur and zoom enlarge the layer a little so that no transparent edge appears.
        const double zoom = qMax(qBound(100, model.backgroundZoom, 300) / 100.0, blur > 0 ? 1.06 : 1.0);
        css += QStringLiteral(
            "body{background:var(--bg);position:relative;isolation:isolate}"
            "body::before{content:\"\";position:fixed;inset:0;z-index:-1;"
            "background:linear-gradient(%1,%1),url(%2) %6% %7%/%8 no-repeat;"
            "transform:scale(%9);transform-origin:%6% %7%;filter:blur(%10px)}%3"
            ".tile,input[type=search]{background:%4;color:%5}")
                   .arg(veil, model.backgroundDataUrl, heading,
                        darkCards ? QStringLiteral("rgba(20,22,26,.78)") : QStringLiteral("rgba(255,255,255,.84)"),
                        darkCards ? QStringLiteral("#e8eaed") : QStringLiteral("#1b1d21"),
                        QString::number(posX), QString::number(posY), size,
                        QString::number(zoom, 'f', 2), QString::number(blur));
    }
    return css;
}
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
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; img-src data:; form-action https:">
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
.tile{animation:dmuIn .45s ease-out both;transition:transform .15s ease,box-shadow .15s ease}
.tile:hover{transform:translateY(-3px);box-shadow:0 6px 18px rgba(0,0,0,.25)}
.tile:nth-child(2){animation-delay:.05s}.tile:nth-child(3){animation-delay:.1s}.tile:nth-child(4){animation-delay:.15s}
.tile:nth-child(n+5){animation-delay:.2s}
@keyframes dmuIn{from{opacity:0;transform:translateY(10px)}}
@media(prefers-reduced-motion:reduce){.tile{animation:none;transition:none}.tile:hover{transform:none}}
%8</style>
%9<main>%1<h1>DMU</h1>
<form action="%2" method="get">%3<input type="search" name="%4" placeholder="Пошук або адреса" autofocus autocomplete="off"><button>Знайти</button></form>
<div class="tiles">%5</div></main>
<footer>DMU Browser %6 · %7</footer></html>)")
        // One multi-argument call: values are never re-scanned for %N (the CSS contains "%3C" in data URLs).
        .arg(badge, escape(form.action), hidden, escape(form.field), tiles,
             escape(appVersion()), escape(authorLine()), themeCss(model), animationMarkup(model.animation));
}

} // namespace dmu
