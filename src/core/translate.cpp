#include "translate.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QUrlQuery>

namespace dmu::translate {

const QList<Language> &languages()
{
    static const QList<Language> list{
        {QStringLiteral("uk"), QStringLiteral("Українська")},
        {QStringLiteral("en"), QStringLiteral("English")},
        {QStringLiteral("pl"), QStringLiteral("Polski")},
        {QStringLiteral("de"), QStringLiteral("Deutsch")},
        {QStringLiteral("fr"), QStringLiteral("Français")},
        {QStringLiteral("es"), QStringLiteral("Español")},
        {QStringLiteral("it"), QStringLiteral("Italiano")},
        {QStringLiteral("pt"), QStringLiteral("Português")},
        {QStringLiteral("cs"), QStringLiteral("Čeština")},
        {QStringLiteral("sk"), QStringLiteral("Slovenčina")},
        {QStringLiteral("ro"), QStringLiteral("Română")},
        {QStringLiteral("hu"), QStringLiteral("Magyar")},
        {QStringLiteral("tr"), QStringLiteral("Türkçe")},
        {QStringLiteral("ru"), QStringLiteral("Русский")},
        {QStringLiteral("ja"), QStringLiteral("日本語")},
        {QStringLiteral("ko"), QStringLiteral("한국어")},
        {QStringLiteral("zh-CN"), QStringLiteral("中文 (简体)")},
        {QStringLiteral("ar"), QStringLiteral("العربية")},
    };
    return list;
}

bool isSupportedLanguage(const QString &code)
{
    for (const Language &language : languages()) {
        if (language.code == code) return true;
    }
    return false;
}

QString languageName(const QString &code)
{
    for (const Language &language : languages()) {
        if (language.code == code) return language.name;
    }
    return code;
}

QUrl endpointUrl(const QString &targetLanguage)
{
    QUrl url(QStringLiteral("https://translate.googleapis.com/translate_a/single"));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("client"), QStringLiteral("gtx"));
    query.addQueryItem(QStringLiteral("sl"), QStringLiteral("auto"));
    query.addQueryItem(QStringLiteral("tl"), targetLanguage);
    query.addQueryItem(QStringLiteral("dt"), QStringLiteral("t"));
    query.addQueryItem(QStringLiteral("ie"), QStringLiteral("UTF-8"));
    query.addQueryItem(QStringLiteral("oe"), QStringLiteral("UTF-8"));
    url.setQuery(query);
    return url;
}

QList<QList<int>> makeBatches(const QStringList &texts, int maxChars, int maxItems)
{
    QList<QList<int>> batches;
    QList<int> current;
    int chars = 0;
    for (int i = 0; i < texts.size(); ++i) {
        const int size = static_cast<int>(texts.at(i).size()) + 1;  // + the newline separator
        if (!current.isEmpty() && (chars + size > maxChars || current.size() >= maxItems)) {
            batches.append(current);
            current.clear();
            chars = 0;
        }
        current.append(i);
        chars += size;
    }
    if (!current.isEmpty()) batches.append(current);
    return batches;
}

QByteArray requestBody(const QStringList &texts)
{
    return "q=" + QUrl::toPercentEncoding(texts.join(QLatin1Char('\n')));
}

std::optional<QStringList> splitTranslation(const QByteArray &response, qsizetype expected,
                                            QString *detectedLanguage)
{
    const QJsonDocument document = QJsonDocument::fromJson(response);
    if (!document.isArray()) return std::nullopt;
    const QJsonArray root = document.array();
    const QJsonArray segments = root.at(0).toArray();
    if (segments.isEmpty()) return std::nullopt;

    QString joined;
    for (const QJsonValue &segment : segments) {
        joined += segment.toArray().at(0).toString();
    }
    if (detectedLanguage) *detectedLanguage = root.at(2).toString();

    QStringList lines = joined.split(QLatin1Char('\n'));
    while (lines.size() > expected && lines.last().trimmed().isEmpty()) lines.removeLast();
    if (lines.size() != expected) return std::nullopt;
    for (QString &line : lines) line = line.trimmed();
    return lines;
}

QString collectScript()
{
    return QStringLiteral(R"JS((function () {
  var st = window.__dmuTr;
  if (st) {  // translating again: restore first
    for (var r = 0; r < st.nodes.length; r++) { if (st.nodes[r].isConnected) st.nodes[r].nodeValue = st.orig[r]; }
    document.title = st.title;
  }
  var skip = {SCRIPT:1, STYLE:1, NOSCRIPT:1, TEXTAREA:1, CODE:1, PRE:1, SVG:1, CANVAS:1, IFRAME:1, OPTION:1, SELECT:1, INPUT:1};
  var walker = document.createTreeWalker(document.body || document.documentElement, NodeFilter.SHOW_TEXT, {
    acceptNode: function (n) {
      var p = n.parentElement;
      if (!p || skip[p.tagName] || p.isContentEditable || p.closest('[translate="no"],.notranslate')) return NodeFilter.FILTER_REJECT;
      return /\p{L}/u.test(n.nodeValue) ? NodeFilter.FILTER_ACCEPT : NodeFilter.FILTER_REJECT;
    }
  });
  var nodes = [], orig = [], texts = [], total = 0;
  while (walker.nextNode()) {
    var n = walker.currentNode, t = n.nodeValue.replace(/\s+/g, ' ').trim();
    if (!t) continue;
    total += t.length;
    if (total > %1 || nodes.length >= 4000) break;
    nodes.push(n); orig.push(n.nodeValue); texts.push(t);
  }
  window.__dmuTr = { nodes: nodes, orig: orig, title: document.title };
  return JSON.stringify({ title: document.title, texts: texts });
})())JS").arg(MaximumPageChars);
}

QString applyScript(const QStringList &translations, const QString &title)
{
    const auto json = [](const QJsonValue &value) {
        const QByteArray array = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
        return QString::fromUtf8(array.mid(1, array.size() - 2));
    };
    return QStringLiteral(R"JS((function (tr, title) {
  var st = window.__dmuTr;
  if (!st) return 0;
  var count = 0;
  for (var i = 0; i < st.nodes.length && i < tr.length; i++) {
    var node = st.nodes[i];
    if (!node.isConnected || !tr[i]) continue;
    var o = st.orig[i], lead = o.match(/^\s*/)[0], trail = o.match(/\s*$/)[0];
    node.nodeValue = lead + tr[i] + trail;
    count++;
  }
  if (title) document.title = title;
  return count;
})(%1, %2))JS")
        .arg(json(QJsonArray::fromStringList(translations)), json(title));
}

QString restoreScript()
{
    return QStringLiteral(R"JS((function () {
  var st = window.__dmuTr;
  if (!st) return 0;
  for (var i = 0; i < st.nodes.length; i++) { if (st.nodes[i].isConnected) st.nodes[i].nodeValue = st.orig[i]; }
  document.title = st.title;
  window.__dmuTr = null;
  return st.nodes.length;
})())JS");
}

QString primaryLanguage(const QString &tag)
{
    const QString trimmed = tag.trimmed().toLower();
    const qsizetype cut = trimmed.indexOf(QRegularExpression(QStringLiteral("[-_]")));
    return cut < 0 ? trimmed : trimmed.left(cut);
}

bool needsTranslation(const QString &pageLanguage, const QString &userLanguage)
{
    const QString page = primaryLanguage(pageLanguage);
    if (page.isEmpty() || page == QLatin1String("x") || page == QLatin1String("und")) return false;
    return page != primaryLanguage(userLanguage);
}

} // namespace dmu::translate
