#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>

// Ядро розширеного менеджера завантажень (без залежності від GUI/мережі):
// планування паралельних частин (HTTP Range), черга, ліміт швидкості,
// розбір заголовків, JSON-сховище. Порт android/.../core/Downloads.kt.
namespace dmu::dl {

struct Config {
    static constexpr int MaxParts = 8;
    static constexpr int MaxConcurrent = 5;
    static constexpr int MaxLimitKbps = 100'000;

    int parts{4};       // 1..8 паралельних частин одного файлу
    int concurrent{3};  // 1..5 файлів одночасно
    int limitKbps{0};   // 0 = без обмеження; загальний ліміт, КБ/с
    bool autoSort{true};

    Config normalized() const;
};

enum class Category { Images, Video, Audio, Documents, Archives, Apps, Other };

QString categoryKey(Category c);
QString categoryFolder(Category c);
QString categoryLabel(Category c);
std::optional<Category> categoryFromKey(const QString &key);
// За розширенням, інакше за MIME.
Category categoryOf(const QString &fileName, const QString &mime);

enum class State { Queued, Running, Paused, Completed, Failed, Cancelled };

QString stateKey(State s);
std::optional<State> stateFromKey(const QString &key);
inline bool isActive(State s) { return s == State::Queued || s == State::Running; }
inline bool isFinished(State s) { return s == State::Completed || s == State::Failed || s == State::Cancelled; }

// Діапазон байтів [start, end] (включно) та скільки з нього вже завантажено.
struct Chunk {
    qint64 start{0};
    qint64 end{0};
    qint64 done{0};

    qint64 length() const { return end - start + 1; }
    qint64 remaining() const { return qMax<qint64>(0, length() - done); }
    bool finished() const { return done >= length(); }
    qint64 nextByte() const { return start + done; }
};

namespace ChunkPlanner {
constexpr qint64 MinChunk = 512 * 1024;
// Ділить total байтів на не більше ніж maxParts частин (кожна не менша за MinChunk, крім єдиної).
QList<Chunk> plan(qint64 total, int maxParts);
qint64 downloaded(const QList<Chunk> &chunks);
} // namespace ChunkPlanner

// Один запис завантаження. total = -1, якщо розмір невідомий; chunks порожній,
// якщо сервер не підтримує Range (тоді singleDone — лічильник єдиного потоку).
struct Task {
    QString id;
    QString url;
    QString fileName;
    QString mime;
    qint64 createdAt{0};
    State state{State::Queued};
    qint64 total{-1};
    QList<Chunk> chunks;
    qint64 singleDone{0};
    bool acceptRanges{false};
    QString validator;  // ETag або Last-Modified: перевіряється при відновленні
    Category category{Category::Other};
    QString error;
    QString location;   // шлях готового файлу
    // Лише в пам'яті:
    bool persist{true};
    qint64 speedBps{0};

    qint64 received() const { return chunks.isEmpty() ? singleDone : ChunkPlanner::downloaded(chunks); }
    // 0..1 або -1, якщо розмір невідомий.
    double fraction() const;
    // Секунди до завершення або -1.
    qint64 etaSeconds() const;
};

namespace Scheduler {
// Ідентифікатори завдань у черзі, які слід запустити зараз, з урахуванням ліміту паралельності.
QStringList nextToStart(const QList<Task> &tasks, int maxConcurrent);
} // namespace Scheduler

// Загальний обмежувач швидкості: кожне читання резервує часовий слот.
// reserve() повертає, скільки наносекунд потрібно почекати перед наступним читанням.
class SpeedLimiter
{
public:
    using Clock = std::function<qint64()>;
    explicit SpeedLimiter(Clock clock = nullptr);

    void setBytesPerSecond(qint64 bytesPerSecond) { bytesPerSecond_ = bytesPerSecond; }
    qint64 bytesPerSecond() const { return bytesPerSecond_; }
    qint64 reserve(int bytes);

private:
    Clock clock_;
    qint64 bytesPerSecond_{0};
    qint64 nextFree_{0};
};

namespace Headers {
// "bytes 0-0/12345" -> 12345; невідомий розмір -> -1.
qint64 totalFromContentRange(const QString &value);
QString validator(const QString &etag, const QString &lastModified);
// Підтримує filename*=UTF-8''... та filename="..."; повертає порожній рядок, якщо імені немає.
QString fileNameFromDisposition(const QString &value);
} // namespace Headers

// Список завдань з обмеженням розміру історії та збереженням у JSON.
class Store
{
public:
    static constexpr int MaxTasks = 200;

    Store() = default;
    explicit Store(const QList<Task> &tasks);

    static Store fromJson(const QByteArray &text);
    QByteArray toJson() const;

    QList<Task> all() const;  // новіші першими
    std::optional<Task> get(const QString &id) const;
    void put(const Task &task);
    std::optional<Task> update(const QString &id, const std::function<Task(const Task &)> &change);
    std::optional<Task> remove(const QString &id);
    QList<Task> clearFinished();
    QString newId(qint64 now) const;
    int size() const { return order_.size(); }

private:
    void trim();

    QHash<QString, Task> items_;
    QStringList order_;  // порядок додавання
};

namespace Format {
QString size(qint64 bytes);
QString eta(qint64 seconds);
} // namespace Format

} // namespace dmu::dl
