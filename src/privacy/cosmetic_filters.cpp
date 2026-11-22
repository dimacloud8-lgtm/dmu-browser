#include "cosmetic_filters.h"

#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

#include <algorithm>

namespace dmu::privacy {

namespace {

bool isValidDomain(const QString &domain)
{
    static const QRegularExpression pattern(QStringLiteral(
        "^(?=.{1,253}$)(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\\.)*[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$"));
    return pattern.match(domain).hasMatch();
}

} // namespace

bool CosmeticFilters::isSafeSelector(const QString &selector)
{
    if (selector.isEmpty() || selector.size() > MaxSelectorLength) return false;
    // Characters that end a rule, open a new one or start an at-rule / comment / escape.
    static const QString forbiddenChars = QStringLiteral("{};<\\\n\r\t@");
    for (const QChar c : selector) {
        if (forbiddenChars.contains(c) || c.unicode() < 0x20) return false;
    }
    const QString lower = selector.toLower();
    static const QStringList forbiddenParts{
        QStringLiteral("/*"), QStringLiteral("*/"), QStringLiteral("url("), QStringLiteral("expression("),
        QStringLiteral("javascript:"), QStringLiteral("image-set("),
        // procedural / extended filters that plain CSS cannot express
        QStringLiteral(":-abp-"), QStringLiteral(":has-text("), QStringLiteral(":contains("), QStringLiteral(":xpath("),
        QStringLiteral(":matches-css"), QStringLiteral(":matches-path("), QStringLiteral(":style("), QStringLiteral(":remove("),
        QStringLiteral(":upward("), QStringLiteral(":min-text-length("), QStringLiteral(":watch-attr("),
        QStringLiteral(":others("), QStringLiteral(":nth-ancestor("), QStringLiteral("+js(")};
    for (const QString &part : forbiddenParts) {
        if (lower.contains(part)) return false;
    }
    // brackets and quotes must be balanced, otherwise the selector swallows the rest of the stylesheet
    int paren = 0, square = 0;
    QChar quote;
    for (const QChar c : selector) {
        if (!quote.isNull()) {
            if (c == quote) quote = QChar();
            continue;
        }
        if (c == QLatin1Char('"') || c == QLatin1Char('\'')) quote = c;
        else if (c == QLatin1Char('(')) ++paren;
        else if (c == QLatin1Char(')') && --paren < 0) return false;
        else if (c == QLatin1Char('[')) ++square;
        else if (c == QLatin1Char(']') && --square < 0) return false;
    }
    return quote.isNull() && paren == 0 && square == 0;
}

bool CosmeticFilters::hostMatches(const QString &host, const QString &domain)
{
    return host == domain || host.endsWith(QLatin1Char('.') + domain);
}

bool CosmeticFilters::parseRule(const QString &lineIn, Rule *rule)
{
    const QString line = lineIn.trimmed();
    if (line.isEmpty() || line.startsWith(QLatin1Char('!')) || line.startsWith(QLatin1Char('['))) return false;
    int separator = line.indexOf(QLatin1String("#@#"));
    bool exception = separator >= 0;
    int length = 3;
    if (!exception) {
        separator = line.indexOf(QLatin1String("##"));
        length = 2;
    }
    if (separator < 0) return false;  // network rule, "#?#" and "#$#" (extended) are not cosmetic hiding
    const QString domains = line.left(separator);
    const QString selector = line.mid(separator + length).trimmed();
    if (!isSafeSelector(selector)) return false;

    Rule parsed;
    parsed.exception = exception;
    parsed.selector = selector;
    if (!domains.isEmpty()) {
        for (QString domain : domains.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            domain = domain.trimmed().toLower();
            const bool negated = domain.startsWith(QLatin1Char('~'));
            if (negated) domain.remove(0, 1);
            if (!isValidDomain(domain)) return false;  // regex or wildcard domains: not supported, skip the whole rule
            (negated ? parsed.exclude : parsed.include).append(domain);
        }
        if (parsed.include.isEmpty() && parsed.exclude.isEmpty()) return false;
    }
    *rule = parsed;
    return true;
}

int CosmeticFilters::addList(const QString &text)
{
    int accepted = 0;
    QSet<QString> known;
    for (const Rule &r : std::as_const(rules_)) {
        known.insert(r.selector + QLatin1Char('|') + r.include.join(QLatin1Char(',')) + QLatin1Char('|')
                     + r.exclude.join(QLatin1Char(',')) + (r.exception ? QLatin1String("!") : QLatin1String("")));
    }
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        if (rules_.size() >= MaxRules) break;
        Rule rule;
        if (!parseRule(line, &rule)) continue;
        const QString key = rule.selector + QLatin1Char('|') + rule.include.join(QLatin1Char(',')) + QLatin1Char('|')
            + rule.exclude.join(QLatin1Char(',')) + (rule.exception ? QLatin1String("!") : QLatin1String(""));
        if (known.contains(key)) continue;
        known.insert(key);
        rules_.append(rule);
        ++accepted;
    }
    return accepted;
}

void CosmeticFilters::clear() { rules_.clear(); }

bool CosmeticFilters::applies(const Rule &rule, const QString &host) const
{
    for (const QString &domain : rule.exclude) {
        if (hostMatches(host, domain)) return false;
    }
    if (rule.include.isEmpty()) return true;
    return std::any_of(rule.include.begin(), rule.include.end(), [&](const QString &d) { return hostMatches(host, d); });
}

QString CosmeticFilters::cssFor(const QString &hostIn) const
{
    const QString host = hostIn.toLower();
    QSet<QString> hidden, allowed;
    for (const Rule &rule : rules_) {
        if (!applies(rule, host)) continue;
        (rule.exception ? allowed : hidden).insert(rule.selector);
    }
    QStringList selectors;
    for (const QString &selector : std::as_const(hidden)) {
        if (!allowed.contains(selector)) selectors.append(selector);
    }
    std::sort(selectors.begin(), selectors.end());
    if (selectors.size() > MaxSelectorsPerPage) selectors = selectors.mid(0, MaxSelectorsPerPage);
    QString css;
    for (const QString &selector : std::as_const(selectors)) {
        // one rule per selector: a selector this engine of the browser does not understand would otherwise
        // invalidate the whole group
        css += selector + QStringLiteral("{display:none!important}");
    }
    return css;
}

QString CosmeticFilters::toText() const
{
    QString text;
    for (const Rule &rule : rules_) {
        QStringList domains = rule.include;
        for (const QString &d : rule.exclude) domains.append(QLatin1Char('~') + d);
        text += domains.join(QLatin1Char(',')) + (rule.exception ? QLatin1String("#@#") : QLatin1String("##"))
            + rule.selector + QLatin1Char('\n');
    }
    return text;
}

bool CosmeticFilters::saveToFile(const QString &path) const
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.write(toText().toUtf8());
    return file.commit();
}

bool CosmeticFilters::loadFromFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024) return false;
    clear();
    addList(QString::fromUtf8(file.readAll()));
    return true;
}

} // namespace dmu::privacy
