#pragma once

#include <QSet>
#include <QString>
#include <QUrl>

namespace dmu::privacy {

struct SafetyVerdict {
    enum class Level { Safe, Suspicious, Malicious };
    Level level{Level::Safe};
    QString reason;  // human readable (Ukrainian), empty when safe
};

// Local protection against phishing and malicious sites: a list of known bad hosts (user-imported, e.g. from
// URLhaus / OpenPhish host exports) plus URL heuristics that need no network: credentials in the address, look-alike
// (homograph) domains, a well-known brand inside a foreign domain, and login pages on bare IP addresses.
class SafeBrowsing
{
public:
    static constexpr int MaxHosts = 500000;

    // Host list: one host per line (also "0.0.0.0 host", "||host^"); returns how many hosts were added.
    int addHostList(const QString &text);
    void clear() { malicious_.clear(); }
    int hostCount() const { return static_cast<int>(malicious_.size()); }
    bool loadFromFile(const QString &path);
    bool saveToFile(const QString &path) const;

    SafetyVerdict check(const QUrl &url) const;

    static bool mixesScripts(const QString &unicodeLabel);

private:
    QSet<QString> malicious_;
};

} // namespace dmu::privacy
