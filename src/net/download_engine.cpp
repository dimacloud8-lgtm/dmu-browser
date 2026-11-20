#include "net/download_engine.h"

#include "core/file_utils.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QSaveFile>
#include <QSet>

namespace dmu {

namespace {
void abortIfRunning(QNetworkReply *r)
{
    // Відповідь, що вже має помилку (наприклад HTTP 404), повторне переривання Qt не любить.
    if (r && !r->isFinished() && r->error() == QNetworkReply::NoError)
        r->abort();
}

constexpr int ReadSlice = 64 * 1024;
constexpr int ConnectionTimeoutMs = 30'000;

#ifdef DMU_VERSION
const char *const UserAgentTail = "DMU-Browser/" DMU_VERSION;
#else
const char *const UserAgentTail = "DMU-Browser";
#endif

bool isHttpUrl(const QUrl &url)
{
    return url.isValid() && !url.host().isEmpty() && (url.scheme() == "http" || url.scheme() == "https");
}

QString nameFromUrl(const QUrl &url)
{
    const QString last = url.path().section('/', -1);
    const QString decoded = QUrl::fromPercentEncoding(last.toUtf8());
    return decoded.trimmed().isEmpty() ? QStringLiteral("download") : decoded;
}
} // namespace

// Потік даних однієї відповіді: читання нарізається на шматки, щоб діяв ліміт швидкості.
struct DownloadEngine::Stream {
    QPointer<QNetworkReply> reply;
    bool blocked{false};
    bool dead{false};
    bool doneCalled{false};
    bool metaChecked{false};
    std::function<void(const QByteArray &)> sink = [](const QByteArray &) {};
    std::function<void()> done = [] {};
};

DownloadEngine::DownloadEngine(QNetworkAccessManager *network, const QString &rootDir, const QString &statePath, QObject *parent)
    : QObject(parent), network_(network), rootDir_(rootDir), statePath_(statePath)
{
    limiter_.setBytesPerSecond(0);
    ticker_.setInterval(1000);
    connect(&ticker_, &QTimer::timeout, this, &DownloadEngine::tick);
    ticker_.start();
}

DownloadEngine::~DownloadEngine()
{
    const QStringList ids = runtime_.keys();
    for (const QString &id : ids) {
        stopStreams(id);
        closeFile(id);
    }
    if (dirty_)
        save();
}

void DownloadEngine::setConfig(const dl::Config &config)
{
    config_ = config.normalized();
    limiter_.setBytesPerSecond(static_cast<qint64>(config_.limitKbps) * 1024);
    schedule();
}

// --- Збереження ------------------------------------------------------------

void DownloadEngine::load()
{
    if (statePath_.isEmpty())
        return;
    QFile f(statePath_);
    if (!f.open(QIODevice::ReadOnly))
        return;
    store_ = dl::Store::fromJson(f.readAll());
    emit changed();
}

void DownloadEngine::save()
{
    dirty_ = false;
    if (statePath_.isEmpty())
        return;
    QDir().mkpath(QFileInfo(statePath_).absolutePath());
    QSaveFile f(statePath_);
    if (!f.open(QIODevice::WriteOnly))
        return;
    f.write(store_.toJson());
    f.commit();
}

// --- Керування -------------------------------------------------------------

QString DownloadEngine::add(const QUrl &url, const QString &suggestedName, bool persist, const RequestExtras &extras)
{
    if (!isHttpUrl(url))
        return {};
    dl::Task t;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    t.id = store_.newId(now);
    while (store_.get(t.id))
        t.id += QLatin1Char('x');
    t.url = url.toString();
    t.fileName = sanitizeFileName(suggestedName.trimmed().isEmpty() ? nameFromUrl(url) : suggestedName);
    t.mime = QStringLiteral("application/octet-stream");
    t.createdAt = now;
    t.category = dl::categoryOf(t.fileName, {});
    t.persist = persist;
    store_.put(t);
    runtime_[t.id].extras = extras;
    markDirty();
    emit changed();
    schedule();
    return t.id;
}

int DownloadEngine::activeCount() const
{
    int n = 0;
    for (const dl::Task &t : store_.all())
        n += dl::isActive(t.state) ? 1 : 0;
    return n;
}

void DownloadEngine::update(const QString &id, const std::function<dl::Task(const dl::Task &)> &change)
{
    store_.update(id, change);
    markDirty();
}

void DownloadEngine::schedule()
{
    for (const QString &id : dl::Scheduler::nextToStart(store_.all(), config_.concurrent))
        start(id);
}

void DownloadEngine::pause(const QString &id)
{
    const auto t = store_.get(id);
    if (!t || !dl::isActive(t->state))
        return;
    stopStreams(id);
    closeFile(id);
    update(id, [](dl::Task x) { x.state = dl::State::Paused; x.speedBps = 0; return x; });
    save();
    emit changed();
    schedule();
}

void DownloadEngine::resume(const QString &id)
{
    const auto t = store_.get(id);
    if (!t || (t->state != dl::State::Paused && t->state != dl::State::Failed))
        return;
    update(id, [](dl::Task x) { x.state = dl::State::Queued; x.error.clear(); return x; });
    emit changed();
    schedule();
}

void DownloadEngine::cancel(const QString &id)
{
    const auto t = store_.get(id);
    if (!t || dl::isFinished(t->state))
        return;
    stopStreams(id);
    closeFile(id);
    if (!t->location.isEmpty())
        QFile::remove(partPath(*t));
    update(id, [](dl::Task x) { x.state = dl::State::Cancelled; x.speedBps = 0; return x; });
    save();
    emit changed();
    schedule();
}

bool DownloadEngine::remove(const QString &id, bool deleteFile)
{
    const auto t = store_.get(id);
    if (!t)
        return false;
    stopStreams(id);
    closeFile(id);
    if (deleteFile && !t->location.isEmpty())
        QFile::remove(t->state == dl::State::Completed ? t->location : partPath(*t));
    runtime_.remove(id);
    store_.remove(id);
    markDirty();
    save();
    emit changed();
    schedule();
    return true;
}

void DownloadEngine::clearFinished()
{
    for (const dl::Task &t : store_.clearFinished())
        runtime_.remove(t.id);
    markDirty();
    save();
    emit changed();
}

// --- Запуск ----------------------------------------------------------------

void DownloadEngine::start(const QString &id)
{
    const auto t = store_.get(id);
    if (!t)
        return;
    update(id, [](dl::Task x) { x.state = dl::State::Running; x.error.clear(); x.speedBps = 0; return x; });
    runtime_[id].lastReceived = t->received();
    emit changed();

    if (t->total > 0 && t->acceptRanges && !t->chunks.isEmpty() && !t->location.isEmpty()) {
        startParts(id);  // докачування з місця зупинки
        return;
    }
    // Без Range (або нове завдання) завантаження починається спочатку.
    update(id, [](dl::Task x) { x.chunks.clear(); x.singleDone = 0; x.total = -1; return x; });
    probe(id);
}

QNetworkRequest DownloadEngine::buildRequest(const QString &id, const dl::Task &task) const
{
    QNetworkRequest req{QUrl(task.url)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(ConnectionTimeoutMs);
    // Без стиснення: байтові діапазони стосуються самого файлу.
    req.setRawHeader("Accept-Encoding", "identity");
    const RequestExtras extras = runtime_.value(id).extras;
    req.setHeader(QNetworkRequest::UserAgentHeader, extras.userAgent.isEmpty() ? QString::fromLatin1(UserAgentTail) : extras.userAgent);
    if (!extras.cookie.isEmpty())
        req.setRawHeader("Cookie", extras.cookie);
    if (!extras.referer.isEmpty())
        req.setRawHeader("Referer", extras.referer.toUtf8());
    return req;
}

std::shared_ptr<DownloadEngine::Stream> DownloadEngine::makeStream(QNetworkReply *reply, const QString &id, int)
{
    auto s = std::make_shared<Stream>();
    s->reply = reply;
    runtime_[id].streams.append(s);
    reply->setReadBufferSize(ReadSlice * 4);  // зворотний тиск: мережа не обганяє ліміт
    connect(reply, &QNetworkReply::readyRead, this, [this, s] { pump(s); });
    connect(reply, &QNetworkReply::finished, this, [this, s] { pump(s); });
    return s;
}

void DownloadEngine::pump(const std::shared_ptr<Stream> &s)
{
    if (s->dead || s->blocked || !s->reply)
        return;
    QNetworkReply *r = s->reply;
    while (r->bytesAvailable() > 0) {
        const QByteArray data = r->read(ReadSlice);
        if (data.isEmpty())
            break;
        s->sink(data);
        if (s->dead || !s->reply)
            return;
        const qint64 waitNs = limiter_.reserve(static_cast<int>(data.size()));
        if (waitNs > 0) {
            s->blocked = true;
            QTimer::singleShot(static_cast<int>(waitNs / 1'000'000) + 1, this, [this, s] {
                s->blocked = false;
                pump(s);
            });
            return;
        }
    }
    if (r->isFinished() && r->bytesAvailable() == 0 && !s->doneCalled) {
        s->doneCalled = true;
        s->done();
        if (s->reply)
            s->reply->deleteLater();
    }
}

// Перший запит із "Range: bytes=0-0": дізнаємося розмір і підтримку Range.
void DownloadEngine::probe(const QString &id)
{
    const auto t = store_.get(id);
    if (!t)
        return;
    QNetworkRequest req = buildRequest(id, *t);
    req.setRawHeader("Range", "bytes=0-0");
    QNetworkReply *reply = network_->get(req);
    const auto s = makeStream(reply, id, -1);
    connect(reply, &QNetworkReply::metaDataChanged, this, [this, id, s] { onProbeMeta(id, s); });
    // Відповідь без метаданих (помилка з'єднання): завершення без метаданих.
    s->done = [this, id, s] {
        if (s->dead || s->metaChecked)
            return;
        fail(id, s->reply ? s->reply->errorString() : QStringLiteral("Помилка з'єднання"));
    };
}

void DownloadEngine::onProbeMeta(const QString &id, const std::shared_ptr<Stream> &s)
{
    if (s->dead || s->metaChecked || !s->reply)
        return;
    QNetworkReply *r = s->reply;
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 0)
        return;
    s->metaChecked = true;

    const QString name = dl::Headers::fileNameFromDisposition(QString::fromUtf8(r->rawHeader("Content-Disposition")));
    const QString mime = r->header(QNetworkRequest::ContentTypeHeader).toString();
    const QString validator = dl::Headers::validator(QString::fromUtf8(r->rawHeader("ETag")), QString::fromUtf8(r->rawHeader("Last-Modified")));
    const auto applyMeta = [&](dl::Task x) {
        // Сервер не може підмінити безпечне ім'я на виконуваний тип (підтвердження вже було за початковим іменем).
        if (!name.isEmpty() && !(isDangerousFileName(name) && !isDangerousFileName(x.fileName)))
            x.fileName = name;
        if (!mime.isEmpty())
            x.mime = mime.section(';', 0, 0).trimmed();
        x.validator = validator;
        x.category = dl::categoryOf(x.fileName, x.mime);
        return x;
    };

    if (status == 206) {
        const qint64 total = dl::Headers::totalFromContentRange(QString::fromUtf8(r->rawHeader("Content-Range")));
        s->dead = true;
        abortIfRunning(r);
        r->deleteLater();
        if (total <= 0) {  // розмір невідомий: звичайне завантаження без частин
            update(id, [&](dl::Task x) { x = applyMeta(x); x.acceptRanges = false; return x; });
            startSingle(id, nullptr);
            return;
        }
        const int parts = config_.parts;
        update(id, [&](dl::Task x) {
            x = applyMeta(x);
            x.total = total;
            x.acceptRanges = true;
            x.chunks = dl::ChunkPlanner::plan(total, parts);
            return x;
        });
        startParts(id);
    } else if (status == 200) {
        // Сервер ігнорує Range: ця ж відповідь стає єдиним потоком.
        const qint64 length = r->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        update(id, [&](dl::Task x) {
            x = applyMeta(x);
            x.acceptRanges = false;
            x.total = length > 0 ? length : -1;
            return x;
        });
        startSingle(id, s);
    } else if (status == 416) {
        s->dead = true;
        abortIfRunning(r);
        r->deleteLater();
        startSingle(id, nullptr);
    } else {
        // Помилка сервера: даємо відповіді завершитися самій (abort під час помилки Qt не любить),
        // тіло відкидається, а завдання позначається невдалим у done().
        s->sink = [](const QByteArray &) {};
        s->done = [this, id, status] { fail(id, QStringLiteral("HTTP %1").arg(status)); };
    }
}

// --- Файл ------------------------------------------------------------------

QString DownloadEngine::chooseLocation(dl::Task &task) const
{
    const QString dir = config_.autoSort ? rootDir_ + QLatin1Char('/') + dl::categoryFolder(task.category) : rootDir_;
    QDir().mkpath(dir);
    QSet<QString> reserved;
    for (const dl::Task &other : store_.all())
        if (other.id != task.id && !other.location.isEmpty())
            reserved.insert(other.location);

    const QFileInfo fi(task.fileName);
    const QString stem = fi.completeBaseName().isEmpty() ? fi.fileName() : fi.completeBaseName();
    const QString suffix = fi.suffix().isEmpty() || fi.completeBaseName().isEmpty() ? QString() : QLatin1Char('.') + fi.suffix();
    for (int i = 0; i < 10'000; ++i) {
        const QString name = i == 0 ? stem + suffix : QStringLiteral("%1 (%2)%3").arg(stem).arg(i).arg(suffix);
        const QString path = QDir(dir).filePath(name);
        if (!QFileInfo::exists(path) && !QFileInfo::exists(path + QStringLiteral(".dmupart")) && !reserved.contains(path))
            return path;
    }
    return QDir(dir).filePath(task.fileName + QStringLiteral(".dup"));
}

bool DownloadEngine::openPartFile(const QString &id, bool truncate)
{
    auto t = store_.get(id);
    if (!t)
        return false;
    if (t->location.isEmpty()) {
        dl::Task copy = *t;
        const QString loc = chooseLocation(copy);
        update(id, [&](dl::Task x) { x.location = loc; return x; });
        t = store_.get(id);
    }
    closeFile(id);
    auto file = std::make_shared<QFile>(partPath(*t));
    QIODevice::OpenMode mode = QIODevice::ReadWrite;
    if (truncate)
        mode |= QIODevice::Truncate;
    if (!file->open(mode))
        return false;
    runtime_[id].file = file;
    return true;
}

void DownloadEngine::closeFile(const QString &id)
{
    const auto it = runtime_.find(id);
    if (it == runtime_.end() || !it->file)
        return;
    it->file->flush();
    it->file->close();
    it->file.reset();
}

void DownloadEngine::stopStreams(const QString &id)
{
    const auto it = runtime_.find(id);
    if (it == runtime_.end())
        return;
    const auto streams = it->streams;
    it->streams.clear();
    for (const auto &s : streams) {
        s->dead = true;
        if (s->reply) {
            abortIfRunning(s->reply);
            s->reply->deleteLater();
        }
    }
}

// --- Єдиний потік ----------------------------------------------------------

void DownloadEngine::startSingle(const QString &id, const std::shared_ptr<Stream> &existing)
{
    const auto t = store_.get(id);
    if (!t)
        return;
    if (!openPartFile(id, true)) {
        if (existing && existing->reply) {
            existing->dead = true;
            abortIfRunning(existing->reply);
            existing->reply->deleteLater();
        }
        fail(id, QStringLiteral("Не вдалося створити файл"));
        return;
    }
    update(id, [](dl::Task x) { x.chunks.clear(); x.singleDone = 0; return x; });

    std::shared_ptr<Stream> s = existing;
    if (!s) {
        QNetworkReply *reply = network_->get(buildRequest(id, *t));
        s = makeStream(reply, id, -1);
    }
    s->sink = [this, id](const QByteArray &data) { onSingleData(id, data); };
    s->done = [this, id, s] { onSingleDone(id, s); };
}

void DownloadEngine::onSingleData(const QString &id, const QByteArray &data)
{
    const auto it = runtime_.find(id);
    if (it == runtime_.end() || !it->file)
        return;
    if (it->file->write(data) != data.size()) {
        fail(id, QStringLiteral("Помилка запису на диск"));
        return;
    }
    update(id, [&](dl::Task x) { x.singleDone += data.size(); return x; });
}

void DownloadEngine::onSingleDone(const QString &id, const std::shared_ptr<Stream> &s)
{
    if (s->dead || !s->reply)
        return;
    const auto t = store_.get(id);
    if (!t)
        return;
    if (s->reply->error() != QNetworkReply::NoError) {
        fail(id, s->reply->errorString());
        return;
    }
    const int status = s->reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status >= 400) {
        fail(id, QStringLiteral("HTTP %1").arg(status));
        return;
    }
    if (t->total > 0 && t->singleDone != t->total) {
        fail(id, QStringLiteral("Файл завантажено не повністю"));
        return;
    }
    complete(id);
}

// --- Паралельні частини ----------------------------------------------------

void DownloadEngine::startParts(const QString &id)
{
    auto t = store_.get(id);
    if (!t)
        return;
    if (t->location.isEmpty()) {
        dl::Task copy = *t;
        const QString loc = chooseLocation(copy);
        update(id, [&](dl::Task x) { x.location = loc; return x; });
        t = store_.get(id);
    }
    // Недокачаний файл зник або змінився: починаємо частини спочатку.
    const QFileInfo part(partPath(*t));
    if (!part.exists() || part.size() != t->total) {
        update(id, [](dl::Task x) {
            for (dl::Chunk &c : x.chunks)
                c.done = 0;
            return x;
        });
    }
    if (!openPartFile(id, false) || !runtime_[id].file->resize(t->total)) {
        fail(id, QStringLiteral("Не вдалося створити файл"));
        return;
    }
    t = store_.get(id);
    bool any = false;
    for (int i = 0; i < t->chunks.size(); ++i) {
        if (!t->chunks[i].finished()) {
            startPart(id, i);
            any = true;
        }
    }
    if (!any)
        complete(id);
}

void DownloadEngine::startPart(const QString &id, int index)
{
    const auto t = store_.get(id);
    if (!t || index < 0 || index >= t->chunks.size())
        return;
    const dl::Chunk c = t->chunks[index];
    QNetworkRequest req = buildRequest(id, *t);
    req.setRawHeader("Range", QByteArray("bytes=") + QByteArray::number(c.nextByte()) + '-' + QByteArray::number(c.end));
    if (!t->validator.isEmpty())
        req.setRawHeader("If-Range", t->validator.toUtf8());
    QNetworkReply *reply = network_->get(req);
    const auto s = makeStream(reply, id, index);
    s->sink = [this, id, index, s](const QByteArray &data) { onPartData(id, index, s, data); };
    s->done = [this, id, index, s] { onPartDone(id, index, s); };
}

void DownloadEngine::onPartData(const QString &id, int index, const std::shared_ptr<Stream> &s, const QByteArray &data)
{
    if (!s->metaChecked && s->reply) {
        s->metaChecked = true;
        const int status = s->reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status != 206) {
            // 200 на запит із If-Range: файл на сервері змінився (або Range не підтримується).
            if (status == 200)
                restartFromScratch(id, QStringLiteral("Файл на сервері змінився"));
            else
                fail(id, QStringLiteral("HTTP %1").arg(status));
            return;
        }
    }
    const auto t = store_.get(id);
    const auto it = runtime_.find(id);
    if (!t || it == runtime_.end() || !it->file || index >= t->chunks.size())
        return;
    const dl::Chunk c = t->chunks[index];
    QByteArray chunkData = data;
    if (chunkData.size() > c.remaining())
        chunkData.truncate(c.remaining());  // сервер не має віддавати зайвого
    if (chunkData.isEmpty())
        return;
    if (!it->file->seek(c.nextByte()) || it->file->write(chunkData) != chunkData.size()) {
        fail(id, QStringLiteral("Помилка запису на диск"));
        return;
    }
    update(id, [&](dl::Task x) { x.chunks[index].done += chunkData.size(); return x; });
}

void DownloadEngine::onPartDone(const QString &id, int index, const std::shared_ptr<Stream> &s)
{
    if (s->dead || !s->reply)
        return;
    const auto t = store_.get(id);
    if (!t || index >= t->chunks.size())
        return;
    if (s->reply->error() != QNetworkReply::NoError) {
        fail(id, s->reply->errorString());
        return;
    }
    if (!s->metaChecked) {
        const int status = s->reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status != 206) {
            if (status == 200)
                restartFromScratch(id, QStringLiteral("Файл на сервері змінився"));
            else
                fail(id, QStringLiteral("HTTP %1").arg(status));
            return;
        }
    }
    if (!t->chunks[index].finished()) {
        fail(id, QStringLiteral("З'єднання обірвано до завершення частини"));
        return;
    }
    for (const dl::Chunk &c : t->chunks)
        if (!c.finished())
            return;  // чекаємо інші частини
    complete(id);
}

void DownloadEngine::restartFromScratch(const QString &id, const QString &why)
{
    Runtime &rt = runtime_[id];
    if (++rt.restarts > 1) {
        fail(id, why);
        return;
    }
    stopStreams(id);
    closeFile(id);
    if (const auto t = store_.get(id); t && !t->location.isEmpty())
        QFile::remove(partPath(*t));
    update(id, [](dl::Task x) {
        x.chunks.clear();
        x.singleDone = 0;
        x.total = -1;
        x.validator.clear();
        x.acceptRanges = false;
        return x;
    });
    probe(id);
}

// --- Завершення ------------------------------------------------------------

void DownloadEngine::complete(const QString &id)
{
    closeFile(id);
    stopStreams(id);
    auto t = store_.get(id);
    if (!t)
        return;
    QString target = t->location;
    if (QFileInfo::exists(target)) {  // файл із такою назвою з'явився зовні
        dl::Task copy = *t;
        copy.id.clear();
        target = chooseLocation(copy);
    }
    if (!QFile::rename(partPath(*t), target)) {
        fail(id, QStringLiteral("Не вдалося перейменувати файл"));
        return;
    }
    const qint64 size = QFileInfo(target).size();
    update(id, [&](dl::Task x) {
        x.state = dl::State::Completed;
        x.location = target;
        x.error.clear();
        x.speedBps = 0;
        if (x.total < 0)
            x.total = size;
        return x;
    });
    save();
    emit changed();
    emit finished(id, true);
    schedule();
}

void DownloadEngine::fail(const QString &id, const QString &error)
{
    stopStreams(id);
    closeFile(id);
    const auto t = store_.get(id);
    if (!t || t->state == dl::State::Failed)
        return;
    update(id, [&](dl::Task x) { x.state = dl::State::Failed; x.error = error.left(200); x.speedBps = 0; return x; });
    save();
    emit changed();
    emit message(error);
    emit finished(id, false);
    schedule();
}

void DownloadEngine::tick()
{
    bool anyRunning = false;
    for (const dl::Task &t : store_.all()) {
        if (t.state != dl::State::Running)
            continue;
        anyRunning = true;
        Runtime &rt = runtime_[t.id];
        const qint64 now = t.received();
        const qint64 speed = qMax<qint64>(0, now - rt.lastReceived);
        rt.lastReceived = now;
        store_.update(t.id, [&](dl::Task x) { x.speedBps = speed; return x; });
        dirty_ = true;
    }
    if (dirty_)
        save();
    if (anyRunning)
        emit changed();
}

} // namespace dmu
