#pragma once

#include <QJsonArray>
#include <QString>
#include <QUrl>

#include <optional>

namespace dmu::reader {

// Article extracted from a page by extractScript(): metadata plus a flat list
// of blocks (headings, paragraphs, lists, quotes, code, images). The page's own
// HTML never reaches the reader view: renderHtml() builds it from these blocks.
struct Article {
    QString title;
    QString byline;
    QString siteName;
    QString language;
    QJsonArray blocks;
    int characters{0};
};

constexpr int MaximumBlocks = 800;
constexpr int MaximumCharacters = 300000;
constexpr int MinimumCharacters = 250;  // shorter pages are not articles

// JavaScript (run in DMU's isolated world) returning JSON text of the article.
QString extractScript();

// Parses the script's answer; nullopt (+ `error`) when the page is no article.
std::optional<Article> parseArticle(const QString &json, QString *error);

// Self-contained reader page: size/font/theme controls, link back to the original.
QString renderHtml(const Article &article, const QUrl &original, bool dark, const QString &accent);

} // namespace dmu::reader
