#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <variant>

namespace dmu::privacy {

struct VaultItem {
    QString host;
    QString username;
    QString password;
    qint64 timeMillis{0};
};

// Portable encrypted vault file shared by the Android and Windows builds:
// {"format":"dmu-vault","v":1,"kdf":"PBKDF2-HMAC-SHA256","iter":N,"salt":b64,"iv":b64,"ct":b64}
// key = PBKDF2(passphrase UTF-8, salt, N) -> 32 bytes; AES-256-GCM, 12-byte IV, 16-byte tag appended to ct,
// AAD = "dmu-vault-v1". Plaintext = {"items":[{"host","user","pass","time"}]}.
namespace vault_crypto {

constexpr int DefaultIterations = 210'000;
constexpr int MinIterations = 100'000;
constexpr int MaxIterations = 2'000'000;
constexpr int MinPassphrase = 8;
constexpr qint64 MaxFileBytes = 8 * 1024 * 1024;
constexpr int MaxItems = 20'000;

struct WrongPassphrase {};
struct Invalid { QString message; };
using ImportResult = std::variant<QList<VaultItem>, WrongPassphrase, Invalid>;

// Empty string on invalid arguments (short passphrase / iteration count out of range / crypto failure).
// `salt`/`iv` are injectable for tests; empty = random.
QString exportVault(const QList<VaultItem> &items, const QString &passphrase, int iterations = DefaultIterations,
                    const QByteArray &salt = {}, const QByteArray &iv = {});
ImportResult importVault(const QByteArray &text, const QString &passphrase);

} // namespace vault_crypto
} // namespace dmu::privacy
