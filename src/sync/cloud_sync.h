#pragma once

#include "core/settings.h"

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>
#include <optional>
#include <variant>

// Хмарна синхронізація без власного сервера: один зашифрований файл "dmu-sync.dmusync" у папці, яку обирає користувач
// (OneDrive, Google Drive, Syncthing, мережева папка). Формат і правила злиття збігаються з Android (CloudSync.kt).
// Паролі сайтів не синхронізуються.
namespace dmu::sync {

constexpr int MaxBookmarks = 2000;
constexpr int MaxHistory = 5000;
constexpr int MaxDevices = 20;
constexpr int MaxTabs = 100;
constexpr int MaxUrl = 2048;
constexpr int MaxTitle = 300;
constexpr qint64 TombstoneTtlMs = 90LL * 24 * 3600 * 1000;
constexpr qint64 DeviceTtlMs = 60LL * 24 * 3600 * 1000;

constexpr int DefaultIterations = 210'000;
constexpr int MinIterations = 100'000;
constexpr int MaxIterations = 2'000'000;
constexpr int MinPassphrase = 8;
constexpr qint64 MaxFileBytes = 8 * 1024 * 1024;
extern const char *const FileName; // "dmu-sync.dmusync"

struct Bookmark {
    QString url;
    QString title;
    qint64 time{0};
    bool deleted{false};
};
struct HistoryItem {
    QString url;
    QString title;
    qint64 time{0};
};
struct Tab {
    QString url;
    QString title;
};
struct Device {
    QString name;
    qint64 time{0};
    QList<Tab> tabs;
};
struct SettingsBlock {
    qint64 time{0};
    QJsonObject values;
};

// Видалення історії за період: записи з часом у [from, to] (мс) видаляються на всіх пристроях; at — коли видалено.
struct HistoryRange {
    qint64 from{0};
    qint64 to{0};
    qint64 at{0};
    bool operator==(const HistoryRange &o) const { return from == o.from && to == o.to && at == o.at; }
};
constexpr int MaxHistoryRanges = 50;
constexpr qint64 RangeTtlMs = 90LL * 24 * 3600 * 1000;
bool coveredByRanges(const QList<HistoryRange> &ranges, qint64 time);

struct Snapshot {
    QList<Bookmark> bookmarks;
    QList<HistoryItem> history;
    QMap<QString, Device> devices;
    std::optional<SettingsBlock> settings;
    // Історію очищено до цього моменту (мс): записи не пізніші за мітку видаляються на всіх пристроях. 0 — не очищали.
    qint64 historyClearedMs{0};
    QList<HistoryRange> historyRanges;

    QByteArray toJson() const;
    // nullopt — не той формат/версія. Недійсні записи пропускаються, ліміти застосовуються (файл із хмари недовірений).
    static std::optional<Snapshot> fromJson(const QByteArray &json);
};

// http(s) і розумна довжина; інакше порожній рядок.
QString cleanUrl(const QString &url);
bool isValidDeviceId(const QString &id);

// Комутативне й ідемпотентне злиття.
Snapshot merge(const Snapshot &a, const Snapshot &b, qint64 nowMs);

// ---- налаштування
// Ключі, що можуть переноситися (спільні для платформ). Секрети, Tor, згода AI, голос TTS і політики лишаються на пристрої.
const QSet<QString> &syncedSettingKeys();
QJsonObject extractSettings(const Settings &settings);        // лише ключі, що існують у Windows-версії
Settings applySettings(Settings current, const QJsonObject &values); // з перевіркою діапазонів; невідомі ключі ігноруються
bool settingsDiffer(const QJsonObject &incoming, const QJsonObject &current);
QString settingsHash(const QJsonObject &values);

// ---- локальний стан і конфігурація
struct Options {
    bool bookmarks{true};
    bool history{true};
    bool tabs{true};
    bool settings{true};
};

struct Config {
    bool enabled{false};
    QString folder;
    Options options;
    bool autoSync{true};
    int intervalMinutes{15};

    QByteArray toJson() const;
    static Config fromJson(const QByteArray &json);
};

struct State {
    QString deviceId;
    QSet<QString> syncedBookmarks;
    QList<Bookmark> tombstones;
    QString settingsHash;
    qint64 settingsTime{0};
    qint64 lastSyncMs{0};
    qint64 historyClearedMs{0};
    QList<HistoryRange> historyRanges;

    QByteArray toJson() const;
    static State fromJson(const QByteArray &json); // порожній/пошкоджений => новий стан із випадковим deviceId
    static State create();
};

struct Record {
    QString url;
    QString title;
    qint64 time{0};
};

struct Local {
    QList<Record> bookmarks;
    QList<Record> history;
    QList<Tab> tabs;
    Settings settings;
};

struct Stats {
    int bookmarksAdded{0};
    int bookmarksRemoved{0};
    int historyAdded{0};
    bool settingsApplied{false};
};

struct Outcome {
    Snapshot toWrite;
    bool applyBookmarks{false};
    QList<Record> bookmarksLive;
    QSet<QString> bookmarksRemoved;
    bool applyHistory{false};
    QList<Record> historyLive;
    QList<HistoryRange> historyRangesToApply; // нові періоди видалення з іншого пристрою
    qint64 historyClearedBefore{0}; // > 0: локальні записи історії не пізніші за цей момент слід видалити
    std::optional<Settings> settings;
    State state;
    Stats stats;
};

Outcome syncOnce(const Local &local, const std::optional<Snapshot> &remote, const State &state, const Options &options,
                 qint64 nowMs, const QString &deviceName);

// Вкладки інших пристроїв (без власного), найновіші спершу.
QList<QPair<QString, Device>> otherDevices(const Snapshot &snapshot, const QString &selfId);

// ---- шифрування файлу
// {"format":"dmu-sync","v":1,"kdf":"PBKDF2-HMAC-SHA256","iter":N,"salt":b64,"iv":b64,"ct":b64}; AES-256-GCM, AAD "dmu-sync-v1".
struct WrongPassphrase {};
struct Invalid {
    QString message;
};
using OpenResult = std::variant<QByteArray, WrongPassphrase, Invalid>;

// Порожній результат: коротка фраза, некоректні ітерації або збій криптографії. salt/iv — лише для тестів.
QByteArray seal(const QByteArray &plain, const QString &passphrase, int iterations = DefaultIterations,
                const QByteArray &salt = {}, const QByteArray &iv = {});
OpenResult open(const QByteArray &file, const QString &passphrase);

} // namespace dmu::sync
