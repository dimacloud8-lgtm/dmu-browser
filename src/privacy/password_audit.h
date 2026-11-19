#pragma once

#include <QList>
#include <QString>

namespace dmu::privacy {

struct AuditEntry {
    qint64 id{0};
    QString host;
    QString username;
    QString password;
    qint64 timeMillis{0};
};

enum class Strength { VeryWeak, Weak, Fair, Strong, VeryStrong };

struct AuditReport {
    QList<QList<AuditEntry>> reused; // groups sharing one password across different sites
    QList<AuditEntry> weak;
    QList<AuditEntry> old;
    QList<AuditEntry> empty;

    int issueCount() const;
};

// Offline hygiene checks: reuse across sites, weak, empty and long-unchanged passwords.
Strength passwordStrength(const QString &password);
AuditReport auditPasswords(const QList<AuditEntry> &entries, qint64 nowMillis, int oldDays = 365);

} // namespace dmu::privacy
