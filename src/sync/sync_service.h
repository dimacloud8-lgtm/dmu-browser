#pragma once

#include "cloud_sync.h"

#include <QMutex>
#include <QString>
#include <optional>
#include <variant>

namespace dmu::sync {

// Файли конфігурації/стану, парольна фраза (DPAPI) і обмін файлом у папці. Qt-віджетів не використовує.
// Методи блокуючі й короткі (файл до 8 МБ); парольна фраза не залишає цей клас у відкритому вигляді.
class SyncService final
{
public:
    struct Failure {
        QString message;
        bool needsPassphrase{false};
        bool needsFolder{false};
    };
    using Result = std::variant<Outcome, Failure>;

    explicit SyncService(QString dataRoot);

    Config config() const;
    void setConfig(Config config);
    bool hasPassphrase() const;
    // false — коротка фраза або DPAPI недоступний.
    bool setPassphrase(const QString &passphrase);
    State loadState();
    void commitState(const State &state);
    // Користувач очистив історію: мітка потрапить у хмару при наступній синхронізації (лише коли синхронізацію ввімкнено).
    void markHistoryCleared(qint64 nowMs);
    // Видалення історії за період [fromMs, toMs]; поширюється при наступній синхронізації.
    void markHistoryRangeCleared(qint64 fromMs, qint64 toMs, qint64 nowMs);
    // Забуває фразу й стан; файл у папці не змінює.
    void reset();

    // Потокобезпечно щодо config(); `options` — дозволені категорії (з урахуванням політики).
    Result run(const Local &local, const Options &options, const QString &deviceName, qint64 nowMs);

private:
    std::optional<QString> passphrase() const;

    QString configPath_;
    QString statePath_;
    QString passphrasePath_;
    mutable QMutex mutex_;
    Config config_;
};

} // namespace dmu::sync
