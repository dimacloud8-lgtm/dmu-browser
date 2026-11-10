#include "file_utils.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

namespace dmu {

namespace {
constexpr int MaximumNameLength = 180;

bool isReservedDeviceName(const QString &baseName)
{
    static const QRegularExpression pattern(
        QStringLiteral("^(?:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])$"),
        QRegularExpression::CaseInsensitiveOption);
    return pattern.match(baseName).hasMatch();
}
} // namespace

QString sanitizeFileName(const QString &name)
{
    // Take only the last path component regardless of separator style.
    QString value = name;
    value = value.mid(value.lastIndexOf(QLatin1Char('/')) + 1);
    value = value.mid(value.lastIndexOf(QLatin1Char('\\')) + 1);

    static const QRegularExpression illegal(
        QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1F]"));
    value.replace(illegal, QStringLiteral("_"));
    value = value.trimmed();
    while (value.endsWith(QLatin1Char('.'))) value.chop(1);
    value = value.trimmed();
    if (value.isEmpty() || value == QLatin1String("..")) {
        return QStringLiteral("download");
    }

    const QFileInfo info(value);
    QString base = info.completeBaseName();
    QString suffix = info.suffix();
    if (isReservedDeviceName(base)) base.prepend(QLatin1Char('_'));

    const int budget = MaximumNameLength - (suffix.isEmpty() ? 0 : suffix.size() + 1);
    base = base.left(qMax(1, budget));
    if (base.isEmpty()) base = QStringLiteral("download");
    return suffix.isEmpty() ? base : base + QLatin1Char('.') + suffix.left(32);
}

QString uniqueFilePath(const QString &directory, const QString &fileName)
{
    const QDir dir(directory);
    if (!dir.exists(fileName)) return dir.filePath(fileName);

    const QFileInfo info(fileName);
    const QString base = info.completeBaseName();
    const QString suffix = info.suffix().isEmpty()
        ? QString() : QLatin1Char('.') + info.suffix();
    for (int index = 1; index < 10000; ++index) {
        const QString candidate = QStringLiteral("%1 (%2)%3")
                                      .arg(base).arg(index).arg(suffix);
        if (!dir.exists(candidate)) return dir.filePath(candidate);
    }
    return dir.filePath(fileName);
}

bool isDangerousFileName(const QString &fileName)
{
    static const QSet<QString> extensions{
        "exe", "msi", "bat", "cmd", "com", "scr", "pif", "ps1", "psm1", "vbs",
        "vbe", "js", "jse", "wsf", "wsh", "hta", "jar", "lnk", "reg", "dll",
        "cpl", "msc", "msp", "appx", "msix", "apk", "sh", "appimage", "iso"};
    return extensions.contains(QFileInfo(fileName).suffix().toLower());
}

QString resolveDataRoot(const QString &applicationDir, const QString &standardRoot)
{
    if (QFileInfo::exists(applicationDir + QStringLiteral("/portable.flag"))) {
        return applicationDir + QStringLiteral("/data");
    }
    return standardRoot;
}

} // namespace dmu
