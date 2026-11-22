#include "safe_browsing.h"

#include "site_utils.h"

#include <QFile>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSaveFile>

namespace dmu::privacy {

namespace {

struct Brand { const char *domain; const char *name; };
// Domains that phishing pages imitate most often (global and Ukrainian services).
constexpr Brand Brands[] = {
    {"google.com", "Google"}, {"paypal.com", "PayPal"}, {"apple.com", "Apple"}, {"icloud.com", "iCloud"},
    {"microsoft.com", "Microsoft"}, {"live.com", "Microsoft"}, {"amazon.com", "Amazon"}, {"facebook.com", "Facebook"},
    {"instagram.com", "Instagram"}, {"netflix.com", "Netflix"}, {"binance.com", "Binance"}, {"github.com", "GitHub"},
    {"privatbank.ua", "ПриватБанк"}, {"monobank.ua", "monobank"}, {"diia.gov.ua", "Дія"}, {"novaposhta.ua", "Нова пошта"},
    {"olx.ua", "OLX"}, {"ukrposhta.ua", "Укрпошта"}, {"telegram.org", "Telegram"}, {"whatsapp.com", "WhatsApp"},
};

bool isIpLiteral(const QString &host)
{
    QHostAddress address;
    return address.setAddress(host);
}

QChar::Script scriptClass(QChar c)
{
    const auto script = c.script();
    if (script == QChar::Script_Latin || script == QChar::Script_Cyrillic || script == QChar::Script_Greek) return script;
    return QChar::Script_Common;
}

} // namespace

bool SafeBrowsing::mixesScripts(const QString &label)
{
    bool latin = false, cyrillic = false, greek = false;
    for (const QChar c : label) {
        switch (scriptClass(c)) {
        case QChar::Script_Latin: latin = true; break;
        case QChar::Script_Cyrillic: cyrillic = true; break;
        case QChar::Script_Greek: greek = true; break;
        default: break;
        }
    }
    return (latin ? 1 : 0) + (cyrillic ? 1 : 0) + (greek ? 1 : 0) > 1;
}

int SafeBrowsing::addHostList(const QString &text)
{
    int added = 0;
    static const QRegularExpression valid(QStringLiteral(
        "^(?=.{1,253}$)(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\\.)+[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$"));
    static const QRegularExpression whitespace(QStringLiteral("\\s+"));
    for (const QString &raw : text.split(QLatin1Char('\n'))) {
        if (malicious_.size() >= MaxHosts) break;
        QString line = raw.section(QLatin1Char('#'), 0, 0).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('!')) || line.startsWith(QLatin1Char('['))) continue;
        if (line.startsWith(QLatin1String("||"))) {
            line.remove(0, 2);
            if (line.endsWith(QLatin1Char('^'))) line.chop(1);
        } else {
            const QStringList tokens = line.split(whitespace, Qt::SkipEmptyParts);
            if (tokens.size() >= 2 && (tokens[0] == QLatin1String("0.0.0.0") || tokens[0] == QLatin1String("127.0.0.1"))) {
                line = tokens[1];
            } else if (tokens.size() == 1) {
                line = tokens[0];
            } else {
                continue;
            }
        }
        const QString host = line.toLower();
        if (valid.match(host).hasMatch() && !malicious_.contains(host)) {
            malicious_.insert(host);
            ++added;
        }
    }
    return added;
}

bool SafeBrowsing::loadFromFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024 * 1024) return false;
    clear();
    addHostList(QString::fromUtf8(file.readAll()));
    return true;
}

bool SafeBrowsing::saveToFile(const QString &path) const
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    QStringList hosts(malicious_.begin(), malicious_.end());
    hosts.sort();
    file.write(hosts.join(QLatin1Char('\n')).toUtf8() + '\n');
    return file.commit();
}

SafetyVerdict SafeBrowsing::check(const QUrl &url) const
{
    using Level = SafetyVerdict::Level;
    if (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")) return {};
    const QString host = url.host(QUrl::EncodeUnicode).toLower();  // ACE form ("xn--…") for look-alike detection
    if (host.isEmpty()) return {};

    // 1. Known bad host or any parent domain of it.
    for (QString candidate = host;;) {
        if (malicious_.contains(candidate)) {
            return {Level::Malicious, QStringLiteral("Адреса є у списку шкідливих або фішингових сайтів (%1).").arg(candidate)};
        }
        const int dot = candidate.indexOf(QLatin1Char('.'));
        if (dot < 0) break;
        candidate = candidate.mid(dot + 1);
        if (!candidate.contains(QLatin1Char('.'))) break;
    }

    // 2. Credentials in the address: "https://paypal.com@evil.example/" shows a trusted name before the "@".
    const QString userInfo = url.userInfo();
    if (!userInfo.isEmpty() && (userInfo.contains(QLatin1Char('.')) || url.password().size() > 0)) {
        return {Level::Suspicious, QStringLiteral("В адресі є імʼя користувача, схоже на назву сайту: справжній сайт — %1.").arg(host)};
    }

    // 3. Look-alike (homograph) domain: letters of different alphabets in one label.
    const QString unicodeHost = QUrl::fromAce(host.toUtf8());
    for (const QString &label : unicodeHost.split(QLatin1Char('.'))) {
        if (mixesScripts(label)) {
            return {Level::Suspicious, QStringLiteral("Домен змішує літери різних алфавітів (схожі символи): %1.").arg(unicodeHost)};
        }
    }

    // 4. A well-known service name inside somebody else's domain ("paypal.com.secure-login.example").
    const QString site = siteOf(host);
    for (const Brand &brand : Brands) {
        const QString domain = QString::fromLatin1(brand.domain);
        if (site != domain && (host.contains(domain + QLatin1Char('.')) || host.contains(domain + QLatin1Char('-'))
                               || host.startsWith(domain.section(QLatin1Char('.'), 0, 0) + QLatin1Char('-')))) {
            return {Level::Suspicious, QStringLiteral("Адреса імітує %1, але належить сайту %2.")
                                           .arg(QString::fromUtf8(brand.name), site)};
        }
    }

    // 5. Login or payment page on a bare IP address.
    if (isIpLiteral(host)) {
        const QString where = (url.path() + QLatin1Char('?') + url.query()).toLower();
        for (const QString &word : {QStringLiteral("login"), QStringLiteral("signin"), QStringLiteral("account"),
                                    QStringLiteral("verify"), QStringLiteral("password"), QStringLiteral("bank"),
                                    QStringLiteral("secure"), QStringLiteral("wallet")}) {
            if (where.contains(word)) {
                return {Level::Suspicious, QStringLiteral("Сторінка входу або оплати на IP-адресі без імені сайту.")};
            }
        }
    }
    return {};
}

} // namespace dmu::privacy
