#include "translate.h"

#include <QRegularExpression>
#include <QUrlQuery>

namespace dmu::translate {

namespace {
const QString ProxySuffix = QStringLiteral(".translate.goog");

bool isTranslationParam(const QString &key)
{
    return key.startsWith(QLatin1String("_x_tr_"));
}

// "example.com" -> "example-com", "my-site.org" -> "my--site-org"
QString encodeHost(const QString &host)
{
    QString out = host;
    out.replace(QLatin1Char('-'), QStringLiteral("--"));
    out.replace(QLatin1Char('.'), QLatin1Char('-'));
    return out;
}

QString decodeHost(const QString &encoded)
{
    const QString marker = QStringLiteral("\x01");
    QString out = encoded;
    out.replace(QStringLiteral("--"), marker);
    out.replace(QLatin1Char('-'), QLatin1Char('.'));
    out.replace(marker, QStringLiteral("-"));
    return out;
}
} // namespace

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

QUrl translatedUrl(const QUrl &original, const QString &targetLanguage)
{
    if (!isSupportedLanguage(targetLanguage)) return {};
    if (original.scheme().toLower() != QLatin1String("https") || original.host().isEmpty()
        || (original.port() != -1 && original.port() != 443)
        || isTranslatedUrl(original)) {
        return {};
    }

    const QString host = QString::fromLatin1(QUrl::toAce(original.host().toLower()));
    if (host.isEmpty()) return {};

    QUrl result;
    result.setScheme(QStringLiteral("https"));
    result.setHost(encodeHost(host) + ProxySuffix);
    result.setPath(original.path(QUrl::FullyEncoded), QUrl::StrictMode);

    QUrlQuery query(original.query(QUrl::FullyEncoded));
    query.addQueryItem(QStringLiteral("_x_tr_sl"), QStringLiteral("auto"));
    query.addQueryItem(QStringLiteral("_x_tr_tl"), targetLanguage);
    query.addQueryItem(QStringLiteral("_x_tr_hl"), targetLanguage);
    query.addQueryItem(QStringLiteral("_x_tr_pto"), QStringLiteral("wapp"));
    result.setQuery(query);
    if (original.hasFragment()) result.setFragment(original.fragment(QUrl::FullyEncoded), QUrl::StrictMode);
    return result.isValid() ? result : QUrl();
}

bool isTranslatedUrl(const QUrl &url)
{
    return url.scheme().toLower() == QLatin1String("https")
        && url.host().toLower().endsWith(ProxySuffix);
}

QUrl originalUrl(const QUrl &translated)
{
    if (!isTranslatedUrl(translated)) return {};
    const QString host = translated.host().toLower();
    const QString encoded = host.left(host.size() - ProxySuffix.size());
    if (encoded.isEmpty()) return {};

    QUrl result;
    result.setScheme(QStringLiteral("https"));
    result.setHost(decodeHost(encoded));
    result.setPath(translated.path(QUrl::FullyEncoded), QUrl::StrictMode);

    QUrlQuery query(translated.query(QUrl::FullyEncoded));
    const auto items = query.queryItems(QUrl::FullyEncoded);
    QUrlQuery kept;
    for (const auto &item : items) {
        if (!isTranslationParam(item.first)) kept.addQueryItem(item.first, item.second);
    }
    if (!kept.isEmpty()) result.setQuery(kept);
    if (translated.hasFragment()) result.setFragment(translated.fragment(QUrl::FullyEncoded), QUrl::StrictMode);
    return result.isValid() && !result.host().isEmpty() ? result : QUrl();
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
