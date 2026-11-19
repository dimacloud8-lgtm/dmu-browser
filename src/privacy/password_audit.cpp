#include "password_audit.h"

#include "privacy/permission_ledger.h"

#include <QHash>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>

namespace dmu::privacy {

namespace {
const QSet<QString> &common()
{
    static const QSet<QString> set{
        "password", "passw0rd", "123456", "1234567", "12345678", "123456789", "1234567890", "qwerty", "qwerty123",
        "qwertyuiop", "111111", "000000", "abc123", "iloveyou", "admin", "admin123", "welcome", "letmein", "monkey",
        "dragon", "football", "login", "master", "sunshine", "princess", "shadow", "trustno1", "654321", "password1",
        "pass1234", "zaq12wsx", "1q2w3e4r", "1qaz2wsx", "qazwsx", "asdfgh", "asdfghjkl", "zxcvbnm", "123123", "121212",
        "ukraine", "slavaukraini", "parol", "пароль", "йцукен"};
    return set;
}

bool hasRun(const QString &text, const QString &sequence, int length = 4)
{
    for (int i = 0; i + length <= sequence.size(); ++i) {
        if (text.contains(sequence.mid(i, length))) return true;
    }
    return false;
}
} // namespace

int AuditReport::issueCount() const
{
    int count = static_cast<int>(weak.size() + old.size() + empty.size());
    for (const auto &group : reused) count += static_cast<int>(group.size());
    return count;
}

Strength passwordStrength(const QString &password)
{
    if (password.isEmpty()) return Strength::VeryWeak;
    const QString lower = password.toLower();
    QSet<QChar> distinct;
    for (const QChar c : password) distinct.insert(c);
    if (common().contains(lower) || distinct.size() == 1) return Strength::VeryWeak;

    int pool = 0;
    const auto any = [&](auto predicate) { return std::any_of(password.cbegin(), password.cend(), predicate); };
    if (any([](QChar c) { return c.isLower(); })) pool += 26;
    if (any([](QChar c) { return c.isUpper(); })) pool += 26;
    if (any([](QChar c) { return c.isDigit(); })) pool += 10;
    if (any([](QChar c) { return !c.isLetter() && !c.isDigit(); })) pool += 33;
    double bits = password.size() * std::log(static_cast<double>(std::max(pool, 2))) / std::log(2.0);

    static const QStringList sequences{"0123456789", "abcdefghijklmnopqrstuvwxyz", "qwertyuiop", "asdfghjkl", "zxcvbnm"};
    for (const QString &seq : sequences) {
        QString reversed = seq;
        std::reverse(reversed.begin(), reversed.end());
        if (hasRun(lower, seq) || hasRun(lower, reversed)) {
            bits -= 18;
            break;
        }
    }
    for (const QString &word : common()) {
        if (word.size() >= 5 && lower.contains(word)) {
            bits -= 18;
            break;
        }
    }
    static const QRegularExpression repeats(QStringLiteral("(.)\\1{2,}"));
    if (repeats.match(password).hasMatch()) bits -= 8;

    if (bits < 28) return Strength::VeryWeak;
    if (bits < 40) return Strength::Weak;
    if (bits < 60) return Strength::Fair;
    if (bits < 80) return Strength::Strong;
    return Strength::VeryStrong;
}

AuditReport auditPasswords(const QList<AuditEntry> &entries, qint64 nowMillis, int oldDays)
{
    AuditReport report;
    QList<QString> order;
    QHash<QString, QList<AuditEntry>> groups;
    for (const AuditEntry &e : entries) {
        if (e.password.isEmpty()) {
            report.empty.append(e);
            continue;
        }
        if (!groups.contains(e.password)) order.append(e.password);
        groups[e.password].append(e);
        if (passwordStrength(e.password) <= Strength::Weak) report.weak.append(e);
    }
    for (const QString &password : order) {
        QList<AuditEntry> group = groups.value(password);
        QSet<QString> hosts;
        for (const AuditEntry &e : group) hosts.insert(e.host);
        if (hosts.size() < 2) continue;
        std::stable_sort(group.begin(), group.end(), [](const AuditEntry &a, const AuditEntry &b) { return a.host < b.host; });
        report.reused.append(group);
    }
    std::stable_sort(report.reused.begin(), report.reused.end(),
                     [](const auto &a, const auto &b) { return a.size() > b.size(); });
    const qint64 threshold = nowMillis - static_cast<qint64>(oldDays) * PermissionLedger::DayMs;
    for (const AuditEntry &e : entries) {
        if (e.timeMillis > 0 && e.timeMillis < threshold) report.old.append(e);
    }
    return report;
}

} // namespace dmu::privacy
