#include "webapp.h"

#include "privacy/site_utils.h"

#include <QCryptographicHash>
#include <QRegularExpression>

namespace dmu::webapp {

bool isInstallable(const QUrl &url)
{
    const QString scheme = url.scheme().toLower();
    return url.isValid() && !url.host().isEmpty() && (scheme == QLatin1String("http") || scheme == QLatin1String("https"));
}

QString makeProfileName(const QUrl &url)
{
    static const QRegularExpression invalid(QStringLiteral("[^a-z0-9]+"));
    QString host = url.host().toLower();
    host.replace(invalid, QStringLiteral("-"));
    host = host.left(17);
    while (host.endsWith(QLatin1Char('-'))) host.chop(1);
    if (host.isEmpty()) host = QStringLiteral("site");
    const QByteArray origin = (url.scheme().toLower() + QLatin1String("://") + url.authority().toLower()).toUtf8();
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(origin, QCryptographicHash::Sha256).toHex().left(6));
    return QStringLiteral("app-%1-%2").arg(host, hash);  // 4 + <=17 + 1 + 6 <= 28 characters
}

QStringList launchArguments(const QUrl &url)
{
    return {QStringLiteral("--profile=") + makeProfileName(url), QStringLiteral("--app=") + QString::fromLatin1(url.toEncoded())};
}

bool sameSite(const QUrl &a, const QUrl &b)
{
    return privacy::siteOf(a.host().toLower()) == privacy::siteOf(b.host().toLower());
}

QString sanitizeFileName(const QString &name)
{
    static const QRegularExpression forbidden(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]"));
    QString clean = name;
    clean.replace(forbidden, QStringLiteral(" "));
    clean = clean.simplified().left(60);
    while (clean.endsWith(QLatin1Char('.'))) clean.chop(1);  // Windows drops trailing dots
    return clean.isEmpty() ? QStringLiteral("Застосунок") : clean;
}

namespace {
// Exec= field of a .desktop file: arguments with spaces or special characters are double-quoted.
QString desktopQuote(const QString &value)
{
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9_@%+=:,./-]+$"));
    if (plain.match(value).hasMatch()) return value;
    QString escaped = value;
    for (const QChar c : {QLatin1Char('\\'), QLatin1Char('"'), QLatin1Char('`'), QLatin1Char('$')}) {
        escaped.replace(c, QStringLiteral("\\") + c);
    }
    escaped.replace(QLatin1Char('%'), QStringLiteral("%%"));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

QString powershellLiteral(const QString &value)
{
    QString escaped = value;
    escaped.replace(QLatin1Char('\''), QStringLiteral("''"));  // inside '…' only the single quote is special
    return QLatin1Char('\'') + escaped + QLatin1Char('\'');
}

// Windows command-line quoting of one argument.
QString windowsArgument(const QString &value)
{
    if (!value.isEmpty() && !value.contains(QRegularExpression(QStringLiteral("[\\s\"]")))) return value;
    QString escaped = value;
    escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}
} // namespace

QString desktopEntry(const QString &name, const QString &executable, const QStringList &arguments, const QString &icon)
{
    QStringList exec{desktopQuote(executable)};
    for (const QString &argument : arguments) exec << desktopQuote(argument);
    QString cleanName = name;
    cleanName.replace(QRegularExpression(QStringLiteral("[\\r\\n]")), QStringLiteral(" "));
    QString text = QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\nExec=%2\nTerminal=false\nCategories=Network;WebBrowser;\n")
                       .arg(cleanName, exec.join(QLatin1Char(' ')));
    if (!icon.isEmpty()) text += QStringLiteral("Icon=%1\n").arg(icon);
    return text;
}

QString powershellShortcutScript(const QString &linkPath, const QString &executable, const QStringList &arguments,
                                 const QString &icon, const QString &description)
{
    QStringList quoted;
    for (const QString &argument : arguments) quoted << windowsArgument(argument);
    return QStringLiteral(
               "$s=(New-Object -ComObject WScript.Shell).CreateShortcut(%1);$s.TargetPath=%2;$s.Arguments=%3;"
               "$s.IconLocation=%4;$s.Description=%5;$s.Save()")
        .arg(powershellLiteral(linkPath), powershellLiteral(executable), powershellLiteral(quoted.join(QLatin1Char(' '))),
             powershellLiteral(icon), powershellLiteral(description.left(250)));
}

} // namespace dmu::webapp
