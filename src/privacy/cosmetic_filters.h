#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace dmu::privacy {

// Cosmetic (element hiding) filters in Adblock Plus / uBlock syntax: "##.ad", "example.com,~www.example.com##div.banner",
// exceptions "example.com#@#.ad". Procedural filters (:has-text, :xpath, +js ...) and anything that could break out of a
// CSS rule are rejected, so the result is plain `selector{display:none!important}` CSS that is safe to inject.
class CosmeticFilters
{
public:
    static constexpr int MaxRules = 30000;
    static constexpr int MaxSelectorLength = 400;
    static constexpr int MaxSelectorsPerPage = 6000;

    // Adds the cosmetic rules of a filter list (other lines are ignored). Returns how many rules were accepted.
    int addList(const QString &text);
    void clear();
    int ruleCount() const { return static_cast<int>(rules_.size()); }

    // CSS that hides the elements for a page on `host` (empty when nothing applies).
    QString cssFor(const QString &host) const;

    // Accepted rules as list text (for saving) and loading it back.
    QString toText() const;
    bool saveToFile(const QString &path) const;
    bool loadFromFile(const QString &path);

    static bool isSafeSelector(const QString &selector);
    static bool hostMatches(const QString &host, const QString &domain);

private:
    struct Rule {
        QStringList include;  // empty: every site
        QStringList exclude;  // "~domain"
        QString selector;
        bool exception{false};
    };

    static bool parseRule(const QString &line, Rule *rule);
    bool applies(const Rule &rule, const QString &host) const;

    QList<Rule> rules_;
};

} // namespace dmu::privacy
