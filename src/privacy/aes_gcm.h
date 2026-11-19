#pragma once

#include <QByteArray>
#include <optional>

namespace dmu::privacy {

// AES-256-GCM with a 12-byte IV and a 16-byte tag. Output of seal() is ciphertext || tag.
// Windows: CNG (bcrypt). Elsewhere (CI/tests): OpenSSL.
std::optional<QByteArray> aesGcmSeal(const QByteArray &key, const QByteArray &iv, const QByteArray &aad, const QByteArray &plain);
// Returns nullopt on authentication failure (wrong key, tampered data).
std::optional<QByteArray> aesGcmOpen(const QByteArray &key, const QByteArray &iv, const QByteArray &aad, const QByteArray &sealed);

} // namespace dmu::privacy
