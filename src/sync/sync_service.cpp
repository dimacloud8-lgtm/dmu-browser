#include "sync_service.h"

#include <algorithm>

#include "security/dpapi.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>

namespace dmu::sync {

namespace {

const std::string Entropy = "dmu-sync-passphrase-v1";

std::optional<QByteArray> readAll(const QString &path, qint64 limit)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    if (file.size() > limit) return QByteArray();   // позначка «завеликий»
    return file.readAll();
}

bool writeAtomic(const QString &path, const QByteArray &data)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    if (file.write(data) != data.size()) return false;
    return file.commit();
}

} // namespace

SyncService::SyncService(QString dataRoot)
    : configPath_(dataRoot + QStringLiteral("/sync_config.json")),
      statePath_(dataRoot + QStringLiteral("/sync_state.json")),
      passphrasePath_(dataRoot + QStringLiteral("/sync_pass.bin"))
{
    if (const auto raw = readAll(configPath_, 64 * 1024)) config_ = Config::fromJson(*raw);
}

Config SyncService::config() const
{
    QMutexLocker lock(&mutex_);
    return config_;
}

void SyncService::setConfig(Config config)
{
    QMutexLocker lock(&mutex_);
    config.enabled = !config.folder.isEmpty();
    config.intervalMinutes = qBound(5, config.intervalMinutes, 1440);
    config_ = config;
    writeAtomic(configPath_, config_.toJson());
}

bool SyncService::hasPassphrase() const { return QFile::exists(passphrasePath_); }

bool SyncService::setPassphrase(const QString &passphrase)
{
    if (passphrase.size() < MinPassphrase || !dpapi::isAvailable()) return false;
    std::string encrypted;
    if (!dpapi::protect(passphrase.toUtf8().toStdString(), Entropy, encrypted)) return false;
    return writeAtomic(passphrasePath_, QByteArray::fromStdString(encrypted));
}

std::optional<QString> SyncService::passphrase() const
{
    const auto raw = readAll(passphrasePath_, 64 * 1024);
    if (!raw || raw->isEmpty()) return std::nullopt;
    std::string plain;
    if (!dpapi::unprotect(raw->toStdString(), Entropy, plain)) return std::nullopt;
    return QString::fromUtf8(plain.data(), static_cast<qsizetype>(plain.size()));
}

State SyncService::loadState()
{
    const auto raw = readAll(statePath_, 16 * 1024 * 1024);
    const State state = State::fromJson(raw.value_or(QByteArray()));
    if (!QFile::exists(statePath_)) writeAtomic(statePath_, state.toJson());
    return state;
}

void SyncService::commitState(const State &state) { writeAtomic(statePath_, state.toJson()); }

void SyncService::markHistoryRangeCleared(qint64 fromMs, qint64 toMs, qint64 nowMs)
{
    if (!config().enabled || fromMs < 0 || toMs < fromMs) return;
    State state = loadState();
    state.historyRanges.append({fromMs, toMs, nowMs});
    while (state.historyRanges.size() > MaxHistoryRanges) state.historyRanges.removeFirst();
    commitState(state);
}

void SyncService::markHistoryCleared(qint64 nowMs)
{
    if (!config().enabled) return;
    State state = loadState();
    state.historyClearedMs = std::max(state.historyClearedMs, nowMs);
    commitState(state);
}

void SyncService::reset()
{
    QFile::remove(passphrasePath_);
    QFile::remove(statePath_);
    QMutexLocker lock(&mutex_);
    Config c = config_;
    c.enabled = false;
    config_ = c;
    writeAtomic(configPath_, config_.toJson());
}

SyncService::Result SyncService::run(const Local &local, const Options &options, const QString &deviceName, qint64 nowMs)
{
    const Config config = this->config();
    if (!config.enabled || config.folder.isEmpty()) return Failure{QStringLiteral("Синхронізацію не налаштовано"), false, true};
    const auto phrase = passphrase();
    if (!phrase) return Failure{QStringLiteral("Введіть парольну фразу синхронізації"), true, false};
    const QDir dir(config.folder);
    if (!dir.exists()) return Failure{QStringLiteral("Папку не знайдено: оберіть її знову"), false, true};
    const QString filePath = dir.filePath(QString::fromLatin1(FileName));

    std::optional<Snapshot> remote;
    if (QFile::exists(filePath)) {
        const auto bytes = readAll(filePath, MaxFileBytes);
        if (!bytes) return Failure{QStringLiteral("Не вдалося прочитати файл синхронізації")};
        if (bytes->isEmpty()) return Failure{QStringLiteral("Файл синхронізації завеликий або порожній")};
        const OpenResult opened = open(*bytes, *phrase);
        if (std::holds_alternative<WrongPassphrase>(opened)) {
            return Failure{QStringLiteral("Невірна парольна фраза або файл змінено"), true, false};
        }
        if (const auto *invalid = std::get_if<Invalid>(&opened)) return Failure{invalid->message};
        remote = Snapshot::fromJson(std::get<QByteArray>(opened));
        if (!remote) return Failure{QStringLiteral("Файл синхронізації пошкоджено або має новішу версію")};
    }

    Outcome outcome = syncOnce(local, remote, loadState(), options, nowMs, deviceName);
    const QByteArray sealed = seal(outcome.toWrite.toJson(), *phrase);
    if (sealed.isEmpty()) return Failure{QStringLiteral("Не вдалося зашифрувати дані синхронізації")};
    if (!writeAtomic(filePath, sealed)) return Failure{QStringLiteral("Не вдалося записати файл синхронізації")};
    return outcome;
}

} // namespace dmu::sync
