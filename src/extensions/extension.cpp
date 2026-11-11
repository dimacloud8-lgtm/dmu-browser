#include "extension.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

namespace dmu {

QStringList Extension::allMatches() const
{
    QStringList all;
    for (const ContentScript &script : scripts) {
        for (const QString &match : script.matches) {
            if (!all.contains(match)) all.append(match);
        }
    }
    return all;
}

namespace extensions {

namespace {

QString escapeRegex(const QString &text)
{
    QString out;
    for (const QChar c : text) {
        if (c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_')
            || c == QLatin1Char('/') || c == QLatin1Char(':') || c == QLatin1Char('@')) {
            out += c;
        } else {
            out += QLatin1Char('\\');
            out += c;
        }
    }
    return out;
}

QStringList stringList(const QJsonValue &value)
{
    QStringList out;
    for (const QJsonValue &item : value.toArray()) {
        if (item.isString() && !item.toString().isEmpty()) out << item.toString();
    }
    return out;
}

bool isSafeRelativePath(const QString &path)
{
    if (path.isEmpty() || path.startsWith(QLatin1Char('/')) || path.startsWith(QLatin1Char('\\'))
        || path.contains(QLatin1Char(':')) || path.contains(QLatin1Char('\0'))) {
        return false;
    }
    for (const QString &part : path.split(QRegularExpression(QStringLiteral("[/\\\\]")))) {
        if (part == QLatin1String("..")) return false;
    }
    return true;
}

QString normalizedRunAt(const QString &value)
{
    if (value == QLatin1String("document_start") || value == QLatin1String("document_end")) return value;
    return QStringLiteral("document_idle");
}

QString jsonString(const QString &value)
{
    // QJsonDocument cannot serialise a bare string: wrap it in an array.
    const QByteArray array = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(array.mid(1, array.size() - 2));
}

QString regexArray(const QStringList &patterns)
{
    QStringList items;
    for (const QString &pattern : patterns) {
        const QString regex = matchPatternToRegex(pattern);
        if (!regex.isEmpty()) items << jsonString(regex);
    }
    return QLatin1Char('[') + items.join(QLatin1Char(',')) + QLatin1Char(']');
}

// Runs `body` only on matching URLs (the fragment is not part of a match).
QString guarded(const ContentScript &script, const QString &body)
{
    return QStringLiteral(
        "(function(){var u=location.href.split('#')[0];"
        "var m=%1,x=%2;"
        "if(!m.some(function(r){return new RegExp(r).test(u)}))return;"
        "if(x.some(function(r){return new RegExp(r).test(u)}))return;"
        "%3})();")
        .arg(regexArray(script.matches), regexArray(script.excludeMatches), body);
}

std::optional<QByteArray> readLimited(const QString &path, qint64 limit)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > limit) return std::nullopt;
    return file.readAll();
}

} // namespace

QString matchPatternToRegex(const QString &pattern)
{
    if (pattern == QLatin1String("<all_urls>")) {
        return QStringLiteral("^https?://[^/]+/.*$");
    }
    static const QRegularExpression shape(QStringLiteral("^(\\*|https?)://([^/]+)(/.*)$"));
    const auto match = shape.match(pattern);
    if (!match.hasMatch()) return {};

    const QString scheme = match.captured(1) == QLatin1String("*")
        ? QStringLiteral("https?") : match.captured(1);

    const QString host = match.captured(2);
    QString hostRegex;
    if (host == QLatin1String("*")) {
        hostRegex = QStringLiteral("[^/]+");
    } else if (host.startsWith(QLatin1String("*."))) {
        const QString rest = host.mid(2);
        if (rest.isEmpty() || rest.contains(QLatin1Char('*'))) return {};
        hostRegex = QStringLiteral("([^/]+\\.)?") + escapeRegex(rest);
    } else {
        if (host.contains(QLatin1Char('*'))) return {};
        hostRegex = escapeRegex(host);
    }

    // Like Chrome, a pattern without an explicit port matches any port.
    if (host != QLatin1String("*") && !host.contains(QLatin1Char(':'))) {
        hostRegex += QStringLiteral("(:[0-9]+)?");
    }

    const QStringList pieces = match.captured(3).split(QLatin1Char('*'));
    QStringList escaped;
    for (const QString &piece : pieces) escaped << escapeRegex(piece);
    return QStringLiteral("^") + scheme + QStringLiteral("://") + hostRegex
        + escaped.join(QStringLiteral(".*")) + QStringLiteral("$");
}

QString slugify(const QString &name)
{
    QString slug;
    for (const QChar c : name.toLower()) {
        if (c.isLetterOrNumber() && c.unicode() < 128) slug += c;
        else if (!slug.isEmpty() && !slug.endsWith(QLatin1Char('-'))) slug += QLatin1Char('-');
    }
    while (slug.endsWith(QLatin1Char('-'))) slug.chop(1);
    if (slug.isEmpty()) {
        slug = QStringLiteral("ext-") + QString::fromLatin1(
            QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha1).toHex().left(8));
    }
    return slug.left(48);
}

std::optional<Extension> parseManifest(const QByteArray &json, QString *error)
{
    const auto fail = [&](const QString &message) -> std::optional<Extension> {
        if (error) *error = message;
        return std::nullopt;
    };
    if (json.size() > MaximumManifestBytes) return fail(QStringLiteral("manifest.json завеликий"));

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (!document.isObject()) {
        return fail(QStringLiteral("manifest.json некоректний: %1").arg(parseError.errorString()));
    }
    const QJsonObject root = document.object();

    Extension extension;
    extension.name = root.value("name").toString().trimmed().left(100);
    if (extension.name.isEmpty() || extension.name.startsWith(QLatin1String("__MSG_"))) {
        return fail(QStringLiteral("У manifest.json немає зрозумілого поля «name» "
                                   "(локалізовані назви __MSG_… не підтримуються)"));
    }
    extension.version = root.value("version").toString().left(40);
    const QString description = root.value("description").toString().left(300);
    extension.description = description.startsWith(QLatin1String("__MSG_")) ? QString() : description;
    extension.id = slugify(extension.name);

    const QJsonArray declared = root.value("content_scripts").toArray();
    for (const QJsonValue &value : declared) {
        const QJsonObject object = value.toObject();
        ContentScript script;
        for (const QString &pattern : stringList(object.value("matches"))) {
            if (matchPatternToRegex(pattern).isEmpty()) {
                extension.warnings << QStringLiteral("Пропущено непідтримуваний шаблон: %1").arg(pattern);
            } else {
                script.matches << pattern;
            }
        }
        for (const QString &pattern : stringList(object.value("exclude_matches"))) {
            if (!matchPatternToRegex(pattern).isEmpty()) script.excludeMatches << pattern;
        }
        for (const QString &path : stringList(object.value("js"))) {
            if (isSafeRelativePath(path)) script.js << path;
            else extension.warnings << QStringLiteral("Небезпечний шлях пропущено: %1").arg(path);
        }
        for (const QString &path : stringList(object.value("css"))) {
            if (isSafeRelativePath(path)) script.css << path;
            else extension.warnings << QStringLiteral("Небезпечний шлях пропущено: %1").arg(path);
        }
        script.runAt = normalizedRunAt(object.value("run_at").toString());
        script.allFrames = object.value("all_frames").toBool(false);
        if (!script.matches.isEmpty() && (!script.js.isEmpty() || !script.css.isEmpty())) {
            extension.scripts << script;
        }
    }
    if (extension.scripts.isEmpty()) {
        return fail(QStringLiteral("Немає придатних content_scripts: розширення використовує "
                                   "фонові сторінки або chrome.* API, які DMU не підтримує."));
    }

    static const QStringList unsupported{"background", "action", "browser_action", "page_action",
                                         "permissions", "host_permissions", "service_worker",
                                         "options_page", "web_accessible_resources"};
    QStringList ignored;
    for (const QString &key : unsupported) {
        if (root.contains(key)) ignored << key;
    }
    if (!ignored.isEmpty()) {
        extension.warnings << QStringLiteral("Не підтримуються й ігноруються: %1").arg(ignored.join(", "));
    }
    return extension;
}

std::optional<UserScript> parseUserScript(const QString &source, const QString &fileName,
                                          QString *error)
{
    const auto fail = [&](const QString &message) -> std::optional<UserScript> {
        if (error) *error = message;
        return std::nullopt;
    };
    if (source.size() > MaximumScriptBytes) return fail(QStringLiteral("Скрипт завеликий"));

    const qsizetype begin = source.indexOf(QStringLiteral("==UserScript=="));
    const qsizetype end = source.indexOf(QStringLiteral("==/UserScript=="));
    if (begin < 0 || end < begin) return fail(QStringLiteral("Немає блоку // ==UserScript=="));

    static const QRegularExpression line(QStringLiteral("^\\s*//\\s*@([\\w-]+)\\s*(.*?)\\s*$"));
    QString name, version, description, runAt;
    QStringList matches, excludes, notes;
    bool noFrames = false;

    for (const QString &text : source.mid(begin, end - begin).split(QLatin1Char('\n'))) {
        const auto match = line.match(text);
        if (!match.hasMatch()) continue;
        const QString key = match.captured(1).toLower();
        const QString value = match.captured(2);
        if (key == QLatin1String("name") && name.isEmpty()) name = value;
        else if (key == QLatin1String("version")) version = value;
        else if (key == QLatin1String("description") && description.isEmpty()) description = value;
        else if (key == QLatin1String("match") || key == QLatin1String("include")) {
            if (!matchPatternToRegex(value).isEmpty()) matches << value;
            else notes << QStringLiteral("Пропущено непідтримуваний @%1: %2").arg(key, value);
        } else if (key == QLatin1String("exclude") || key == QLatin1String("exclude-match")) {
            if (!matchPatternToRegex(value).isEmpty()) excludes << value;
        } else if (key == QLatin1String("run-at")) {
            runAt = value == QLatin1String("document-start") ? QStringLiteral("document_start")
                : value == QLatin1String("document-end") ? QStringLiteral("document_end")
                : QStringLiteral("document_idle");
        } else if (key == QLatin1String("noframes")) {
            noFrames = true;
        } else if (key == QLatin1String("grant") && value != QLatin1String("none")) {
            notes << QStringLiteral("GM_* API (@grant %1) не підтримується").arg(value);
        }
    }
    if (name.isEmpty()) name = QFileInfo(fileName).completeBaseName();
    if (matches.isEmpty()) {
        return fail(QStringLiteral("У скрипті немає придатних @match/@include (https://…)."));
    }

    ContentScript script;
    script.matches = matches;
    script.excludeMatches = excludes;
    script.js << QStringLiteral("script.user.js");
    script.runAt = runAt.isEmpty() ? QStringLiteral("document_idle") : runAt;
    script.allFrames = !noFrames;

    UserScript result;
    result.extension.name = name.left(100);
    result.extension.version = version.left(40);
    result.extension.description = description.left(300);
    result.extension.id = slugify(name);
    result.extension.scripts << script;
    result.extension.warnings = notes;

    QJsonObject manifest{
        {"manifest_version", 3},
        {"name", result.extension.name},
        {"version", version.isEmpty() ? QStringLiteral("1.0") : version.left(40)},
        {"description", result.extension.description},
        {"content_scripts", QJsonArray{QJsonObject{
            {"matches", QJsonArray::fromStringList(script.matches)},
            {"exclude_matches", QJsonArray::fromStringList(script.excludeMatches)},
            {"js", QJsonArray{QStringLiteral("script.user.js")}},
            {"run_at", script.runAt},
            {"all_frames", script.allFrames}}}},
    };
    result.manifestJson = QJsonDocument(manifest).toJson(QJsonDocument::Indented);
    return result;
}

QList<InjectableScript> buildScripts(const Extension &extension, QStringList *warnings)
{
    QList<InjectableScript> out;
    const QDir root(extension.directory);
    const QString canonicalRoot = QFileInfo(extension.directory).canonicalFilePath();
    const auto warn = [&](const QString &text) { if (warnings) *warnings << text; };

    const auto readInside = [&](const QString &relative) -> std::optional<QString> {
        const QFileInfo info(root.filePath(relative));
        const QString canonical = info.canonicalFilePath();
        if (canonical.isEmpty() || canonicalRoot.isEmpty()
            || !canonical.startsWith(canonicalRoot + QLatin1Char('/'))) {
            warn(QStringLiteral("%1: файл відсутній або поза каталогом розширення").arg(relative));
            return std::nullopt;
        }
        const auto data = readLimited(canonical, MaximumScriptBytes);
        if (!data) {
            warn(QStringLiteral("%1: не вдалося прочитати (або завеликий)").arg(relative));
            return std::nullopt;
        }
        return QString::fromUtf8(*data);
    };

    int index = 0;
    for (const ContentScript &script : extension.scripts) {
        const QString prefix = QStringLiteral("dmu-ext:%1:%2").arg(extension.id).arg(index++);

        QString css;
        for (const QString &path : script.css) {
            if (const auto text = readInside(path)) css += *text + QLatin1Char('\n');
        }
        if (!css.isEmpty()) {
            const QString body = QStringLiteral(
                "var s=document.createElement('style');s.textContent=%1;"
                "(document.head||document.documentElement).appendChild(s);").arg(jsonString(css));
            out.append({prefix + QStringLiteral(":css"), guarded(script, body),
                        script.runAt, script.allFrames});
        }
        int fileIndex = 0;
        for (const QString &path : script.js) {
            if (const auto text = readInside(path)) {
                // Errors in one script must not stop the others.
                const QString body = QStringLiteral("try{\n%1\n}catch(e){console.error('DMU extension %2:',e)}")
                                         .arg(*text, extension.name.toHtmlEscaped().replace(QLatin1Char('\''), QString()));
                out.append({prefix + QStringLiteral(":js%1").arg(fileIndex++), guarded(script, body),
                            script.runAt, script.allFrames});
            }
        }
    }
    return out;
}

} // namespace extensions
} // namespace dmu
