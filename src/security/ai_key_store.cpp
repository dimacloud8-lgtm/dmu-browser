#include "security/ai_key_store.h"

#include "core/assistant.h"
#include "security/dpapi.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace dmu::ai {

namespace {
constexpr const char *Entropy = "dmu-ai-key-v1";
constexpr qint64 MaxFileBytes = 16 * 1024;
} // namespace

bool KeyStore::has() const { return !path_.isEmpty() && QFileInfo::exists(path_); }

bool KeyStore::save(const QString &key) const
{
    if (path_.isEmpty() || !dpapi::isAvailable() || !key::looksValid(key)) return false;
    std::string encrypted;
    if (!dpapi::protect(key::normalize(key).toUtf8().toStdString(), Entropy, encrypted)) return false;
    if (!QDir().mkpath(QFileInfo(path_).absolutePath())) return false;
    QSaveFile file(path_);
    if (!file.open(QIODevice::WriteOnly)) return false;
    if (file.write(encrypted.data(), static_cast<qint64>(encrypted.size())) != static_cast<qint64>(encrypted.size())) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

std::optional<QString> KeyStore::load() const
{
    if (!has() || !dpapi::isAvailable()) return std::nullopt;
    QFile file(path_);
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaxFileBytes) return std::nullopt;
    const QByteArray raw = file.readAll();
    if (raw.isEmpty()) return std::nullopt;
    std::string plain;
    if (!dpapi::unprotect(raw.toStdString(), Entropy, plain)) return std::nullopt;
    const QString key = QString::fromUtf8(plain.data(), static_cast<qsizetype>(plain.size()));
    return key::looksValid(key) ? std::optional<QString>(key) : std::nullopt;
}

bool KeyStore::remove() const { return !has() || QFile::remove(path_); }

} // namespace dmu::ai
