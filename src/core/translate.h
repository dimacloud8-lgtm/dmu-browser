#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

namespace dmu::translate {

struct Language {
    QString code;  // BCP-47 as used by Google Translate
    QString name;  // shown in the UI
};

const QList<Language> &languages();
bool isSupportedLanguage(const QString &code);
QString languageName(const QString &code);

// ---- in-page translation (no proxy site: the text is translated by DMU itself)
//
// The page text is collected by JavaScript, sent in batches to Google's public
// translate endpoint (the text of the page leaves the computer) and written back
// into the same text nodes, so the original can be restored without reloading.

constexpr int MaximumBatchChars = 3800;
constexpr int MaximumBatchItems = 60;
constexpr int MaximumPageChars = 120000;

QUrl endpointUrl(const QString &targetLanguage);
// Indexes of `texts` grouped into batches that fit one request each.
QList<QList<int>> makeBatches(const QStringList &texts, int maxChars = MaximumBatchChars,
                              int maxItems = MaximumBatchItems);
// "q=<percent-encoded texts joined by newlines>".
QByteArray requestBody(const QStringList &texts);
// Parses the endpoint answer into exactly `expected` strings (one per input
// line); nullopt when the number of lines does not match.
std::optional<QStringList> splitTranslation(const QByteArray &response, qsizetype expected,
                                            QString *detectedLanguage = nullptr);

// JavaScript run in DMU's isolated world of the page.
QString collectScript();                                                       // -> JSON {title, texts}
QString applyScript(const QStringList &translations, const QString &title);   // aligned with collected texts
QString restoreScript();

// Primary language subtag in lower case: "en-US" -> "en", "" -> "".
QString primaryLanguage(const QString &tag);

// True when the page language is known and differs from the user's language.
bool needsTranslation(const QString &pageLanguage, const QString &userLanguage);

} // namespace dmu::translate
