#include "reader.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace dmu::reader {

namespace {

QString escape(const QString &text) { return text.toHtmlEscaped(); }

bool isWebUrl(const QString &value, QUrl *out = nullptr)
{
    const QUrl url(value, QUrl::StrictMode);
    const QString scheme = url.scheme().toLower();
    const bool ok = url.isValid() && !url.host().isEmpty()
        && (scheme == QLatin1String("http") || scheme == QLatin1String("https"));
    if (ok && out) *out = url;
    return ok;
}

// A paragraph is a list of runs: {x: text} or {x: text, h: link}.
QString renderRuns(const QJsonArray &runs)
{
    QString html;
    for (const QJsonValue &value : runs) {
        const QJsonObject run = value.toObject();
        const QString text = run.value("x").toString();
        if (text.isEmpty()) continue;
        QUrl link;
        if (isWebUrl(run.value("h").toString(), &link)) {
            html += QStringLiteral("<a href=\"%1\" rel=\"noreferrer noopener\">%2</a>")
                        .arg(escape(link.toString(QUrl::FullyEncoded)), escape(text));
        } else {
            html += escape(text);
        }
    }
    return html;
}

QString renderBlock(const QJsonObject &block)
{
    const QString type = block.value("t").toString();
    if (type == QLatin1String("h")) {
        const int level = qBound(2, block.value("l").toInt(2), 4);
        return QStringLiteral("<h%1>%2</h%1>").arg(level).arg(escape(block.value("x").toString()));
    }
    if (type == QLatin1String("p")) {
        const QString html = renderRuns(block.value("r").toArray());
        return html.isEmpty() ? QString() : QStringLiteral("<p>%1</p>").arg(html);
    }
    if (type == QLatin1String("q")) {
        return QStringLiteral("<blockquote>%1</blockquote>").arg(renderRuns(block.value("r").toArray()));
    }
    if (type == QLatin1String("pre")) {
        return QStringLiteral("<pre>%1</pre>").arg(escape(block.value("x").toString()));
    }
    if (type == QLatin1String("ul") || type == QLatin1String("ol")) {
        QString items;
        for (const QJsonValue &item : block.value("i").toArray()) {
            const QString html = renderRuns(item.toArray());
            if (!html.isEmpty()) items += QStringLiteral("<li>%1</li>").arg(html);
        }
        return items.isEmpty() ? QString() : QStringLiteral("<%1>%2</%1>").arg(type, items);
    }
    if (type == QLatin1String("img")) {
        QUrl source;
        if (!isWebUrl(block.value("s").toString(), &source)) return {};
        const QString caption = block.value("c").toString();
        return QStringLiteral("<figure><img src=\"%1\" alt=\"%2\" loading=\"lazy\" referrerpolicy=\"no-referrer\">%3</figure>")
            .arg(escape(source.toString(QUrl::FullyEncoded)), escape(block.value("a").toString()),
                 caption.isEmpty() ? QString() : QStringLiteral("<figcaption>%1</figcaption>").arg(escape(caption)));
    }
    return {};
}

} // namespace

QString extractScript()
{
    return QStringLiteral(R"JS((function () {
  var MAXB = %1, MAXC = %2;
  var BAD = /(^|[\s_-])(comment|comments|sidebar|share|sharing|social|promo|advert|ads|ad-|related|recommend|newsletter|subscribe|cookie|consent|footer|menu|nav|breadcrumb|popup|modal|toolbar|paywall)([\s_-]|$)/i;
  var SKIP = {SCRIPT:1,STYLE:1,NOSCRIPT:1,NAV:1,ASIDE:1,FOOTER:1,FORM:1,IFRAME:1,BUTTON:1,SVG:1,CANVAS:1,SELECT:1,INPUT:1,TEXTAREA:1,TEMPLATE:1,DIALOG:1,VIDEO:1,AUDIO:1,OBJECT:1,EMBED:1,HEADER:1};
  function text(e) { return (e.textContent || '').replace(/\s+/g, ' ').trim(); }
  function hidden(e) { var s = getComputedStyle(e); return s.display === 'none' || s.visibility === 'hidden'; }
  function bad(e) { return SKIP[e.tagName] || BAD.test((e.className && e.className.baseVal === undefined ? e.className : '') + ' ' + (e.id || '')) || hidden(e); }

  function pickRoot() {
    var sel = ['article', '[itemprop="articleBody"]', '[role="main"]', 'main', '#content', '.post-content', '.entry-content', '.article-body'];
    for (var i = 0; i < sel.length; i++) {
      var list = document.querySelectorAll(sel[i]);
      for (var j = 0; j < list.length; j++) { if (text(list[j]).length > 600) return list[j]; }
    }
    var scores = new Map(), best = null, bestScore = 0, ps = document.querySelectorAll('p');
    for (var k = 0; k < ps.length; k++) {
      var t = text(ps[k]); if (t.length < 60 || bad(ps[k].parentElement || ps[k])) continue;
      var score = 1 + t.split(',').length + Math.min(3, Math.floor(t.length / 100));
      var parent = ps[k].parentElement, grand = parent && parent.parentElement;
      if (parent) scores.set(parent, (scores.get(parent) || 0) + score);
      if (grand) scores.set(grand, (scores.get(grand) || 0) + score / 2);
    }
    scores.forEach(function (v, e) { if (v > bestScore) { bestScore = v; best = e; } });
    return best || document.body;
  }

  function runs(e) {
    var out = [];
    (function walk(n, link) {
      for (var c = n.firstChild; c; c = c.nextSibling) {
        if (c.nodeType === 3) { var t = c.nodeValue.replace(/\s+/g, ' '); if (t.trim() || out.length) out.push(link ? {x: t, h: link} : {x: t}); }
        else if (c.nodeType === 1 && !SKIP[c.tagName] && !hidden(c)) {
          if (c.tagName === 'BR') { out.push({x: ' '}); continue; }
          var href = c.tagName === 'A' ? c.href : null;
          walk(c, href && /^https?:/i.test(href) ? href : link);
        }
      }
    })(e, null);
    if (out.length) { out[0].x = out[0].x.replace(/^\s+/, ''); out[out.length - 1].x = out[out.length - 1].x.replace(/\s+$/, ''); }
    return out.filter(function (r) { return r.x; });
  }

  var blocks = [], chars = 0;
  function push(b, n) { if (blocks.length < MAXB && chars < MAXC) { blocks.push(b); chars += n; } }
  function walkBlocks(root) {
    for (var c = root.firstElementChild; c; c = c.nextElementSibling) {
      if (blocks.length >= MAXB || chars >= MAXC) return;
      if (bad(c)) continue;
      var tag = c.tagName;
      if (/^H[1-6]$/.test(tag)) {
        var h = text(c); if (h) push({t: 'h', l: Math.min(4, Math.max(2, +tag[1])), x: h}, h.length);
      } else if (tag === 'P') {
        var r = runs(c), n = r.reduce(function (s, x) { return s + x.x.length; }, 0); if (n > 0) push({t: 'p', r: r}, n);
      } else if (tag === 'BLOCKQUOTE') {
        var q = runs(c), qn = q.reduce(function (s, x) { return s + x.x.length; }, 0); if (qn > 0) push({t: 'q', r: q}, qn);
      } else if (tag === 'PRE') {
        var pt = (c.textContent || '').replace(/\s+$/, ''); if (pt) push({t: 'pre', x: pt.slice(0, 5000)}, pt.length);
      } else if (tag === 'UL' || tag === 'OL') {
        var items = [], li = c.children, count = 0;
        for (var i = 0; i < li.length && i < 100; i++) { if (li[i].tagName === 'LI' && !hidden(li[i])) { var lr = runs(li[i]); if (lr.length) { items.push(lr); count += lr.length; } } }
        if (items.length) push({t: tag.toLowerCase(), i: items}, count * 20);
      } else if (tag === 'IMG' || tag === 'PICTURE') {
        var img = tag === 'IMG' ? c : c.querySelector('img');
        if (img && img.src && img.naturalWidth !== 1 && (img.naturalWidth === 0 || img.naturalWidth >= 120)) push({t: 'img', s: img.currentSrc || img.src, a: img.alt || ''}, 10);
      } else if (tag === 'FIGURE') {
        var fi = c.querySelector('img'), cap = c.querySelector('figcaption');
        if (fi && fi.src && (fi.naturalWidth === 0 || fi.naturalWidth >= 120)) push({t: 'img', s: fi.currentSrc || fi.src, a: fi.alt || '', c: cap ? text(cap) : ''}, 10);
      } else {
        walkBlocks(c);
      }
    }
  }

  var root = pickRoot();
  walkBlocks(root);
  var h1 = document.querySelector('h1');
  var meta = function (n) { var m = document.querySelector('meta[name="' + n + '"],meta[property="' + n + '"]'); return m ? (m.getAttribute('content') || '') : ''; };
  var by = meta('author') || meta('article:author') || (document.querySelector('[rel="author"],.byline,.author') || {textContent: ''}).textContent;
  var total = blocks.reduce(function (s, b) { return s + (b.t === 'p' || b.t === 'q' ? b.r.reduce(function (a, x) { return a + x.x.length; }, 0) : b.t === 'h' || b.t === 'pre' ? (b.x || '').length : 0); }, 0);
  return JSON.stringify({
    title: (h1 && text(h1).length > 8 ? text(h1) : document.title) || document.title,
    byline: (by || '').replace(/\s+/g, ' ').trim().slice(0, 120),
    site: meta('og:site_name') || location.hostname,
    lang: document.documentElement.lang || '',
    blocks: blocks, chars: total
  });
})())JS").arg(MaximumBlocks).arg(MaximumCharacters);
}

std::optional<Article> parseArticle(const QString &json, QString *error)
{
    const auto fail = [&](const QString &message) -> std::optional<Article> {
        if (error) *error = message;
        return std::nullopt;
    };
    const QJsonDocument document = QJsonDocument::fromJson(json.toUtf8());
    if (!document.isObject()) return fail(QStringLiteral("Не вдалося прочитати сторінку"));
    const QJsonObject object = document.object();

    Article article;
    article.title = object.value("title").toString().trimmed().left(300);
    article.byline = object.value("byline").toString().trimmed().left(120);
    article.siteName = object.value("site").toString().trimmed().left(100);
    article.language = object.value("lang").toString().left(20);
    article.characters = object.value("chars").toInt();
    const QJsonArray blocks = object.value("blocks").toArray();
    for (const QJsonValue &block : blocks) {
        if (article.blocks.size() >= MaximumBlocks) break;
        if (block.isObject()) article.blocks.append(block);
    }
    if (article.characters < MinimumCharacters || article.blocks.size() < 2) {
        return fail(QStringLiteral("Ця сторінка не схожа на статтю"));
    }
    return article;
}

QString renderHtml(const Article &article, const QUrl &original, bool dark, const QString &accent)
{
    static const QRegularExpression hexColor(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    const QString accentColor = hexColor.match(accent).hasMatch() ? accent : QStringLiteral("#2f6df6");

    QString body;
    for (const QJsonValue &value : article.blocks) body += renderBlock(value.toObject());

    const QString originalLink = isWebUrl(original.toString())
        ? QStringLiteral("<a href=\"%1\" rel=\"noreferrer noopener\">%2</a>")
              .arg(escape(original.toString(QUrl::FullyEncoded)), escape(original.host()))
        : QString();
    const QString meta = QStringList{article.byline.isEmpty() ? QString() : escape(article.byline),
                                     article.siteName.isEmpty() ? QString() : escape(article.siteName)}
                             .join(QStringLiteral(" · "));

    // The page script only changes CSS classes/variables; the article is plain escaped markup.
    return QStringLiteral(R"HTML(<!doctype html><html lang="%1"><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; img-src https: http: data:; style-src 'unsafe-inline'; script-src 'unsafe-inline'; form-action 'none'; base-uri 'none'">
<meta name="referrer" content="no-referrer"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>%2</title>
<style>
:root{--bg:%3;--fg:%4;--muted:%5;--accent:%6;--size:20px;--font:Georgia,'Times New Roman',serif}
body.sepia{--bg:#f4ecd8;--fg:#433422;--muted:#7a6a55}
body.dark{--bg:#16181c;--fg:#e1e3e6;--muted:#8c9199}
body.sans{--font:'Segoe UI',system-ui,Arial,sans-serif}
html{background:var(--bg)}
body{margin:0;background:var(--bg);color:var(--fg);font:var(--size)/1.7 var(--font)}
.bar{position:sticky;top:0;display:flex;gap:6px;align-items:center;justify-content:center;padding:8px;background:var(--bg);border-bottom:1px solid var(--muted);font:14px system-ui,sans-serif;z-index:2}
.bar button{padding:4px 10px;border:1px solid var(--muted);border-radius:6px;background:transparent;color:var(--fg);cursor:pointer}
.bar a{color:var(--accent)}
main{max-width:720px;margin:0 auto;padding:28px 20px 80px}
h1{font-size:1.7em;line-height:1.25;margin:.2em 0 .3em}
.meta{color:var(--muted);font:14px system-ui,sans-serif;margin-bottom:1.6em}
h2,h3,h4{line-height:1.3;margin:1.6em 0 .5em}
p,li{overflow-wrap:anywhere}a{color:var(--accent)}
img{max-width:100%;height:auto;border-radius:6px}figure{margin:1.4em 0}figcaption{color:var(--muted);font:14px system-ui,sans-serif}
blockquote{margin:1.2em 0;padding-left:1em;border-left:3px solid var(--accent);color:var(--muted)}
pre{overflow:auto;padding:12px;background:rgba(127,127,127,.15);border-radius:6px;font-size:.8em}
</style>
<div class="bar"><button id="smaller" title="Менший шрифт">A−</button><button id="bigger" title="Більший шрифт">A+</button>
<button id="font" title="Шрифт">Aa</button><button id="theme" title="Тема">◐</button> %7</div>
<main><h1>%2</h1><div class="meta">%8</div>%9</main>
<script>
(function(){var s=20,t=['','sepia','dark'],i=%10,b=document.body;
function sz(d){s=Math.max(14,Math.min(34,s+d));document.documentElement.style.setProperty('--size',s+'px')}
function th(){b.className=(t[i]||'')+(b.classList.contains('sans')?' sans':'')}
smaller.onclick=function(){sz(-2)};bigger.onclick=function(){sz(2)};
font.onclick=function(){b.classList.toggle('sans')};
theme.onclick=function(){i=i+1;if(i>2)i=0;var sans=b.classList.contains('sans');b.className=t[i]||'';if(sans)b.classList.add('sans')};
th();})();
</script></html>)HTML")
        .arg(escape(article.language.isEmpty() ? QStringLiteral("uk") : article.language),
             escape(article.title), dark ? QStringLiteral("#16181c") : QStringLiteral("#ffffff"),
             dark ? QStringLiteral("#e1e3e6") : QStringLiteral("#1b1d21"),
             dark ? QStringLiteral("#8c9199") : QStringLiteral("#6b7280"), accentColor,
             originalLink.isEmpty() ? QString() : QStringLiteral("· ") + originalLink, meta, body)
        .arg(dark ? 2 : 0);
}

} // namespace dmu::reader
