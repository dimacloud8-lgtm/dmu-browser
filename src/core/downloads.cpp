#include "core/downloads.h"

#include "core/file_utils.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>
#include <QtGlobal>
#include <algorithm>
#include <chrono>

namespace dmu::dl {

Config Config::normalized() const
{
    Config c = *this;
    c.parts = std::clamp(parts, 1, MaxParts);
    c.concurrent = std::clamp(concurrent, 1, MaxConcurrent);
    c.limitKbps = std::clamp(limitKbps, 0, MaxLimitKbps);
    return c;
}

// --- Категорії -------------------------------------------------------------

namespace {

struct CategoryInfo {
    Category category;
    const char *key;
    const char *folder;
    const char *label;
};

const CategoryInfo kCategories[] = {
    {Category::Images, "images", "Images", "Зображення"},
    {Category::Video, "video", "Video", "Відео"},
    {Category::Audio, "audio", "Audio", "Аудіо"},
    {Category::Documents, "documents", "Documents", "Документи"},
    {Category::Archives, "archives", "Archives", "Архіви"},
    {Category::Apps, "apps", "Apps", "Програми"},
    {Category::Other, "other", "Other", "Інше"},
};

const CategoryInfo &info(Category c)
{
    for (const auto &i : kCategories)
        if (i.category == c)
            return i;
    return kCategories[6];
}

const QHash<QString, Category> &extensionMap()
{
    static const QHash<QString, Category> map = [] {
        QHash<QString, Category> m;
        const auto put = [&m](Category c, std::initializer_list<const char *> exts) {
            for (const char *e : exts)
                m.insert(QString::fromLatin1(e), c);
        };
        put(Category::Images, {"jpg", "jpeg", "png", "gif", "webp", "bmp", "svg", "heic", "heif", "avif", "tif", "tiff", "ico"});
        put(Category::Video, {"mp4", "mkv", "webm", "avi", "mov", "m4v", "3gp", "flv", "wmv", "ts"});
        put(Category::Audio, {"mp3", "m4a", "aac", "ogg", "oga", "opus", "wav", "flac", "wma", "amr"});
        put(Category::Documents, {"pdf", "doc", "docx", "xls", "xlsx", "ppt", "pptx", "odt", "ods", "odp", "txt", "rtf", "csv",
                                  "epub", "fb2", "md", "html", "htm", "mhtml", "json", "xml"});
        put(Category::Archives, {"zip", "rar", "7z", "tar", "gz", "tgz", "bz2", "xz", "zst"});
        put(Category::Apps, {"apk", "apks", "xapk", "aab", "exe", "msi", "dmg", "deb", "rpm", "appimage"});
        return m;
    }();
    return map;
}

} // namespace

QString categoryKey(Category c) { return QString::fromLatin1(info(c).key); }
QString categoryFolder(Category c) { return QString::fromLatin1(info(c).folder); }
QString categoryLabel(Category c) { return QString::fromUtf8(info(c).label); }

std::optional<Category> categoryFromKey(const QString &key)
{
    for (const auto &i : kCategories)
        if (key == QLatin1String(i.key))
            return i.category;
    return std::nullopt;
}

Category categoryOf(const QString &fileName, const QString &mime)
{
    const qsizetype dot = fileName.lastIndexOf('.');
    if (dot > 0 && dot < fileName.size() - 1) {
        const auto it = extensionMap().constFind(fileName.mid(dot + 1).toLower());
        if (it != extensionMap().constEnd())
            return it.value();
    }
    const QString m = mime.section(';', 0, 0).trimmed().toLower();
    if (m.startsWith("image/")) return Category::Images;
    if (m.startsWith("video/")) return Category::Video;
    if (m.startsWith("audio/")) return Category::Audio;
    if (m.startsWith("text/") || m == "application/pdf") return Category::Documents;
    if (m == "application/zip" || m == "application/x-rar-compressed" || m == "application/gzip"
        || m == "application/x-7z-compressed")
        return Category::Archives;
    if (m == "application/vnd.microsoft.portable-executable" || m == "application/x-msdownload"
        || m == "application/x-msi" || m == "application/vnd.android.package-archive")
        return Category::Apps;
    return Category::Other;
}

// --- Стани -----------------------------------------------------------------

QString stateKey(State s)
{
    switch (s) {
    case State::Queued: return "queued";
    case State::Running: return "running";
    case State::Paused: return "paused";
    case State::Completed: return "completed";
    case State::Failed: return "failed";
    case State::Cancelled: return "cancelled";
    }
    return "failed";
}

std::optional<State> stateFromKey(const QString &key)
{
    for (State s : {State::Queued, State::Running, State::Paused, State::Completed, State::Failed, State::Cancelled})
        if (stateKey(s) == key)
            return s;
    return std::nullopt;
}

// --- Частини ---------------------------------------------------------------

QList<Chunk> ChunkPlanner::plan(qint64 total, int maxParts)
{
    if (total <= 0)
        return {};
    const qint64 wanted = std::clamp(maxParts, 1, Config::MaxParts);
    const qint64 parts = qMin(wanted, qMax<qint64>(1, total / MinChunk));
    const qint64 base = total / parts;
    const qint64 extra = total % parts;
    QList<Chunk> result;
    qint64 start = 0;
    for (qint64 i = 0; i < parts; ++i) {
        const qint64 length = base + (i < extra ? 1 : 0);
        result.append(Chunk{start, start + length - 1, 0});
        start += length;
    }
    return result;
}

qint64 ChunkPlanner::downloaded(const QList<Chunk> &chunks)
{
    qint64 sum = 0;
    for (const Chunk &c : chunks)
        sum += c.done;
    return sum;
}

double Task::fraction() const
{
    if (state == State::Completed)
        return 1.0;
    if (total > 0)
        return std::clamp(static_cast<double>(received()) / static_cast<double>(total), 0.0, 1.0);
    return -1.0;
}

qint64 Task::etaSeconds() const
{
    if (state == State::Running && speedBps > 0 && total > 0)
        return qMax<qint64>(0, total - received()) / speedBps;
    return -1;
}

QStringList Scheduler::nextToStart(const QList<Task> &tasks, int maxConcurrent)
{
    qsizetype running = 0;
    QList<const Task *> queued;
    for (const Task &t : tasks) {
        if (t.state == State::Running) ++running;
        else if (t.state == State::Queued) queued.append(&t);
    }
    const qsizetype free = qMax<qsizetype>(0, std::clamp(maxConcurrent, 1, Config::MaxConcurrent) - running);
    std::stable_sort(queued.begin(), queued.end(), [](const Task *a, const Task *b) { return a->createdAt < b->createdAt; });
    QStringList ids;
    for (qsizetype i = 0; i < queued.size() && i < free; ++i)
        ids.append(queued[i]->id);
    return ids;
}

// --- Обмежувач швидкості ---------------------------------------------------

SpeedLimiter::SpeedLimiter(Clock clock)
    : clock_(clock ? std::move(clock) : Clock([] {
          return static_cast<qint64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                         std::chrono::steady_clock::now().time_since_epoch())
                                         .count());
      }))
{
}

qint64 SpeedLimiter::reserve(int bytes)
{
    const qint64 limit = bytesPerSecond_;
    if (limit <= 0 || bytes <= 0)
        return 0;
    const qint64 now = clock_();
    const qint64 start = qMax(nextFree_, now);
    nextFree_ = start + static_cast<qint64>(bytes) * 1'000'000'000LL / limit;
    return start - now;
}

// --- Заголовки -------------------------------------------------------------

qint64 Headers::totalFromContentRange(const QString &value)
{
    const qsizetype slash = value.indexOf('/');
    if (slash < 0)
        return -1;
    bool ok = false;
    const qint64 total = value.mid(slash + 1).trimmed().toLongLong(&ok);
    return (ok && total >= 0) ? total : -1;
}

QString Headers::validator(const QString &etag, const QString &lastModified)
{
    QString v;
    if (!etag.trimmed().isEmpty() && !etag.startsWith("W/"))
        v = etag;
    else if (!lastModified.trimmed().isEmpty())
        v = lastModified;
    return v.left(200);
}

QString Headers::fileNameFromDisposition(const QString &value)
{
    if (value.trimmed().isEmpty())
        return {};
    static const QRegularExpression ext(R"re(filename\*\s*=\s*[^']*'[^']*'([^;]+))re", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression plain(R"re(filename\s*=\s*"?([^";]+)"?)re", QRegularExpression::CaseInsensitiveOption);
    if (const auto m = ext.match(value); m.hasMatch()) {
        const QString decoded = QUrl::fromPercentEncoding(m.captured(1).trimmed().toUtf8());
        return sanitizeFileName(decoded);
    }
    if (const auto m = plain.match(value); m.hasMatch())
        return sanitizeFileName(m.captured(1).trimmed());
    return {};
}

// --- Сховище ---------------------------------------------------------------

Store::Store(const QList<Task> &tasks)
{
    for (const Task &t : tasks)
        put(t);
}

QList<Task> Store::all() const
{
    QList<Task> list;
    list.reserve(order_.size());
    for (const QString &id : order_)
        list.append(items_.value(id));
    std::stable_sort(list.begin(), list.end(), [](const Task &a, const Task &b) { return a.createdAt > b.createdAt; });
    return list;
}

std::optional<Task> Store::get(const QString &id) const
{
    const auto it = items_.constFind(id);
    if (it == items_.constEnd())
        return std::nullopt;
    return it.value();
}

void Store::put(const Task &task)
{
    if (!items_.contains(task.id))
        order_.append(task.id);
    items_.insert(task.id, task);
    trim();
}

std::optional<Task> Store::update(const QString &id, const std::function<Task(const Task &)> &change)
{
    const auto it = items_.find(id);
    if (it == items_.end())
        return std::nullopt;
    it.value() = change(it.value());
    return it.value();
}

std::optional<Task> Store::remove(const QString &id)
{
    const auto it = items_.find(id);
    if (it == items_.end())
        return std::nullopt;
    const Task removed = it.value();
    items_.erase(it);
    order_.removeAll(id);
    return removed;
}

QList<Task> Store::clearFinished()
{
    QList<Task> removed;
    for (const QString &id : QStringList(order_)) {
        if (isFinished(items_.value(id).state))
            if (const auto t = remove(id))
                removed.append(*t);
    }
    return removed;
}

QString Store::newId(qint64 now) const
{
    return QString::number(now, 36) + QString::number(order_.size(), 36);
}

// Історія обмежена: найстаріші завершені записи видаляються першими.
void Store::trim()
{
    while (order_.size() > MaxTasks) {
        const Task *victim = nullptr;
        for (const QString &id : std::as_const(order_)) {
            const Task &t = items_[id];
            if (isFinished(t.state) && (!victim || t.createdAt < victim->createdAt))
                victim = &t;
        }
        if (!victim)
            break;
        const QString id = victim->id;
        items_.remove(id);
        order_.removeAll(id);
    }
}

QByteArray Store::toJson() const
{
    QJsonArray tasks;
    for (const QString &id : order_) {
        const Task &t = items_[id];
        if (!t.persist)
            continue;
        QJsonArray chunks;
        for (const Chunk &c : t.chunks)
            chunks.append(QJsonObject{{"s", static_cast<double>(c.start)}, {"e", static_cast<double>(c.end)},
                                      {"d", static_cast<double>(c.done)}});
        tasks.append(QJsonObject{
            {"id", t.id}, {"url", t.url}, {"name", t.fileName}, {"mime", t.mime},
            {"at", static_cast<double>(t.createdAt)}, {"state", stateKey(t.state)},
            {"total", static_cast<double>(t.total)}, {"single", static_cast<double>(t.singleDone)},
            {"ranges", t.acceptRanges}, {"validator", t.validator}, {"cat", categoryKey(t.category)},
            {"error", t.error}, {"location", t.location}, {"chunks", chunks},
        });
    }
    return QJsonDocument(QJsonObject{{"v", 1}, {"tasks", tasks}}).toJson(QJsonDocument::Compact);
}

Store Store::fromJson(const QByteArray &text)
{
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(text, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return Store();

    QList<Task> list;
    for (const QJsonValue &v : doc.object().value("tasks").toArray()) {
        const QJsonObject o = v.toObject();
        const QString id = o.value("id").toString();
        const QUrl url(o.value("url").toString());
        // Ідентифікатор потрапляє в ім'я файлу: заборонені роздільники шляху.
        if (id.isEmpty() || id.contains('/') || id.contains('\\') || !url.isValid()
            || (url.scheme() != "http" && url.scheme() != "https") || url.host().isEmpty())
            continue;
        const auto state = stateFromKey(o.value("state").toString());
        if (!state)
            continue;

        Task t;
        t.id = id;
        t.url = url.toString();
        t.fileName = sanitizeFileName(o.value("name").toString());
        t.mime = o.value("mime").toString("application/octet-stream");
        t.createdAt = static_cast<qint64>(o.value("at").toDouble());
        // Процес міг завершитися посеред завантаження: активні стають призупиненими.
        t.state = isActive(*state) ? State::Paused : *state;
        t.total = o.contains("total") ? static_cast<qint64>(o.value("total").toDouble(-1)) : -1;
        t.singleDone = qMax<qint64>(0, static_cast<qint64>(o.value("single").toDouble()));
        t.acceptRanges = o.value("ranges").toBool();
        t.validator = o.value("validator").toString();
        t.category = categoryFromKey(o.value("cat").toString()).value_or(categoryOf(t.fileName, {}));
        t.error = o.value("error").toString().left(200);
        t.location = o.value("location").toString().left(500);

        for (const QJsonValue &cv : o.value("chunks").toArray()) {
            if (t.chunks.size() >= Config::MaxParts)
                break;
            const QJsonObject co = cv.toObject();
            const qint64 s = static_cast<qint64>(co.value("s").toDouble(-1));
            const qint64 e = static_cast<qint64>(co.value("e").toDouble(-1));
            if (s < 0 || e < s)
                continue;
            t.chunks.append(Chunk{s, e, std::clamp<qint64>(static_cast<qint64>(co.value("d").toDouble()), 0, e - s + 1)});
        }
        list.append(t);
    }
    return Store(list);
}

// --- Форматування ----------------------------------------------------------

QString Format::size(qint64 bytes)
{
    if (bytes < 0) return "?";
    if (bytes < 1024) return QString("%1 Б").arg(bytes);
    if (bytes < 1024LL * 1024) return QString("%1 КБ").arg(bytes / 1024);
    if (bytes < 1024LL * 1024 * 1024) return QString("%1 МБ").arg(bytes / 1048576.0, 0, 'f', 1);
    return QString("%1 ГБ").arg(bytes / 1073741824.0, 0, 'f', 2);
}

QString Format::eta(qint64 seconds)
{
    if (seconds < 0) return {};
    if (seconds < 60) return QString("%1 с").arg(seconds);
    if (seconds < 3600) return QString("%1 хв %2 с").arg(seconds / 60).arg(seconds % 60);
    return QString("%1 год %2 хв").arg(seconds / 3600).arg((seconds % 3600) / 60);
}

} // namespace dmu::dl
