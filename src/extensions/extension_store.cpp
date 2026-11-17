#include "extension_store.h"

#include "core/json_io.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>

namespace dmu {

namespace {
constexpr int ArchiveTimeoutMs = 60 * 1000;
}

ExtensionStore::ExtensionStore(QString rootDirectory, QObject *parent)
    : QObject(parent), root_(std::move(rootDirectory))
{
    load();
}

void ExtensionStore::load()
{
    extensions_.clear();
    disabled_.clear();
    if (const auto state = readJsonFile(root_ + QStringLiteral("/state.json")); state && state->isObject()) {
        for (const QJsonValue &value : state->object().value("disabled").toArray()) {
            disabled_ << value.toString();
        }
    }

    const QDir root(root_);
    for (const QString &name : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (name.startsWith(QLatin1Char('.'))) continue;
        QFile manifest(root.filePath(name + QStringLiteral("/manifest.json")));
        if (!manifest.open(QIODevice::ReadOnly)) continue;
        QString error;
        auto extension = extensions::parseManifest(manifest.read(extensions::MaximumManifestBytes + 1), &error);
        if (!extension) continue;
        extension->id = name;
        extension->directory = root.filePath(name);
        extension->enabled = !disabled_.contains(name);
        extensions_.append(*extension);
    }
}

void ExtensionStore::saveState() const
{
    writeJsonAtomic(root_ + QStringLiteral("/state.json"),
                  QJsonDocument(QJsonObject{{"disabled", QJsonArray::fromStringList(disabled_)}}));
}

std::optional<Extension> ExtensionStore::inspectFolder(const QString &folder, QString *error)
{
    QFile manifest(QDir(folder).filePath(QStringLiteral("manifest.json")));
    if (!manifest.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("У папці немає manifest.json");
        return std::nullopt;
    }
    return extensions::parseManifest(manifest.read(extensions::MaximumManifestBytes + 1), error);
}

bool ExtensionStore::copyTree(const QString &from, const QString &to, QString *error)
{
    const auto fail = [&](const QString &message) { if (error) *error = message; return false; };
    const QString canonicalFrom = QFileInfo(from).canonicalFilePath();
    if (canonicalFrom.isEmpty()) return fail(QStringLiteral("Папку не знайдено"));
    if (!QDir().mkpath(to)) return fail(QStringLiteral("Не вдалося створити каталог розширення"));

    qint64 total = 0;
    int files = 0;
    QDirIterator it(canonicalFrom, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        const QFileInfo info = it.fileInfo();
        if (info.isSymLink()) continue;  // never follow links out of the folder
        const QString relative = QDir(canonicalFrom).relativeFilePath(info.absoluteFilePath());
        if (relative.startsWith(QStringLiteral(".git/")) || relative == QLatin1String(".git")) continue;
        const QString target = QDir(to).filePath(relative);
        if (info.isDir()) {
            QDir().mkpath(target);
            continue;
        }
        if (++files > extensions::MaximumFiles) return fail(QStringLiteral("Забагато файлів у розширенні"));
        total += info.size();
        if (total > extensions::MaximumTotalBytes) return fail(QStringLiteral("Розширення завелике"));
        QDir().mkpath(QFileInfo(target).absolutePath());
        if (!QFile::copy(info.absoluteFilePath(), target)) return fail(QStringLiteral("Не вдалося скопіювати %1").arg(relative));
    }
    return true;
}

bool ExtensionStore::installFolder(const QString &folder, QString *error)
{
    const auto parsed = inspectFolder(folder, error);
    if (!parsed) return false;
    if (!QDir().mkpath(root_)) {
        if (error) *error = QStringLiteral("Немає доступу до каталогу розширень");
        return false;
    }

    const QString staging = QDir(root_).filePath(QStringLiteral(".staging-") + parsed->id);
    QDir(staging).removeRecursively();
    if (!copyTree(folder, staging, error)) {
        QDir(staging).removeRecursively();
        return false;
    }
    const QString target = QDir(root_).filePath(parsed->id);
    QDir(target).removeRecursively();
    if (!QDir().rename(staging, target)) {
        QDir(staging).removeRecursively();
        if (error) *error = QStringLiteral("Не вдалося встановити розширення");
        return false;
    }
    disabled_.removeAll(parsed->id);
    saveState();
    load();
    emit changed();
    return true;
}

bool ExtensionStore::installUserScript(const QString &file, QString *error)
{
    QFile script(file);
    if (!script.open(QIODevice::ReadOnly) || script.size() > extensions::MaximumScriptBytes) {
        if (error) *error = QStringLiteral("Не вдалося прочитати скрипт (або він завеликий)");
        return false;
    }
    const QByteArray bytes = script.readAll();
    const auto parsed = extensions::parseUserScript(QString::fromUtf8(bytes), file, error);
    if (!parsed) return false;

    QTemporaryDir staging;
    if (!staging.isValid()) {
        if (error) *error = QStringLiteral("Не вдалося створити тимчасовий каталог");
        return false;
    }
    QFile manifest(staging.filePath(QStringLiteral("manifest.json")));
    QFile code(staging.filePath(QStringLiteral("script.user.js")));
    if (!manifest.open(QIODevice::WriteOnly) || !code.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("Не вдалося записати файли розширення");
        return false;
    }
    manifest.write(parsed->manifestJson);
    code.write(bytes);
    manifest.close();
    code.close();
    return installFolder(staging.path(), error);
}

std::optional<QString> ExtensionStore::extractArchive(const QString &archive, QTemporaryDir *into,
                                                      QString *error)
{
    const auto fail = [&](const QString &message) -> std::optional<QString> { if (error) *error = message; return std::nullopt; };
    QTemporaryDir &unpacked = *into;
    if (!unpacked.isValid()) return fail(QStringLiteral("Не вдалося створити тимчасовий каталог"));

    QProcess tool;
#ifdef Q_OS_WIN
    // The bsdtar shipped with Windows reads zip; a GNU tar earlier in PATH (Git) does not.
    const QString systemTar = qEnvironmentVariable("SystemRoot") + QStringLiteral("/System32/tar.exe");
    const QString program = QFileInfo::exists(systemTar) ? systemTar : QStringLiteral("tar.exe");
    const QStringList arguments{QStringLiteral("-xf"), archive, QStringLiteral("-C"), unpacked.path()};
#else
    const QString program = QStandardPaths::findExecutable(QStringLiteral("unzip"));
    const QStringList arguments{QStringLiteral("-q"), QStringLiteral("-o"), archive,
                                QStringLiteral("-d"), unpacked.path()};
    if (program.isEmpty()) return fail(QStringLiteral("Для розпакування потрібна утиліта unzip"));
#endif
    tool.start(program, arguments);
    if (!tool.waitForFinished(ArchiveTimeoutMs) || tool.exitCode() != 0) {
        tool.kill();
        return fail(QStringLiteral("Не вдалося розпакувати архів (потрібен .zip)"));
    }

    // manifest.json at the top level or inside the single top-level folder.
    QString folder = unpacked.path();
    if (!QFileInfo::exists(folder + QStringLiteral("/manifest.json"))) {
        const QStringList directories = QDir(folder).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        folder.clear();
        for (const QString &name : directories) {
            if (QFileInfo::exists(unpacked.filePath(name + QStringLiteral("/manifest.json")))) {
                folder = unpacked.filePath(name);
                break;
            }
        }
        if (folder.isEmpty()) return fail(QStringLiteral("В архіві немає manifest.json"));
    }
    return folder;
}

bool ExtensionStore::installArchive(const QString &archive, QString *error)
{
    QTemporaryDir unpacked;
    const auto folder = extractArchive(archive, &unpacked, error);
    return folder && installFolder(*folder, error);
}

bool ExtensionStore::remove(const QString &id)
{
    const auto it = std::find_if(extensions_.begin(), extensions_.end(),
                                 [&](const Extension &e) { return e.id == id; });
    if (it == extensions_.end()) return false;
    QDir(it->directory).removeRecursively();
    disabled_.removeAll(id);
    saveState();
    load();
    emit changed();
    return true;
}

void ExtensionStore::setEnabled(const QString &id, bool enabled)
{
    for (Extension &extension : extensions_) {
        if (extension.id != id || extension.enabled == enabled) continue;
        extension.enabled = enabled;
        if (enabled) disabled_.removeAll(id);
        else disabled_ << id;
        saveState();
        emit changed();
        return;
    }
}

QList<InjectableScript> ExtensionStore::injectableScripts(QStringList *warnings) const
{
    QList<InjectableScript> all;
    for (const Extension &extension : extensions_) {
        if (extension.enabled) all += extensions::buildScripts(extension, warnings);
    }
    return all;
}

} // namespace dmu
