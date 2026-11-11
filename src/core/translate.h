#pragma once

#include <QList>
#include <QString>
#include <QUrl>

namespace dmu::translate {

struct Language {
    QString code;  // BCP-47 as used by Google Translate
    QString name;  // shown in the UI
};

const QList<Language> &languages();
bool isSupportedLanguage(const QString &code);
QString languageName(const QString &code);

// Website translation through the Google Translate proxy (<host>.translate.goog).
// The page address is sent to Google; only https pages on the default port
// can be translated. Returns an invalid URL otherwise.
QUrl translatedUrl(const QUrl &original, const QString &targetLanguage);

bool isTranslatedUrl(const QUrl &url);

// Reverses translatedUrl(); invalid URL when `url` is not a translated page.
QUrl originalUrl(const QUrl &translated);

// Primary language subtag in lower case: "en-US" -> "en", "" -> "".
QString primaryLanguage(const QString &tag);

// True when the page language is known and differs from the user's language.
bool needsTranslation(const QString &pageLanguage, const QString &userLanguage);

} // namespace dmu::translate
