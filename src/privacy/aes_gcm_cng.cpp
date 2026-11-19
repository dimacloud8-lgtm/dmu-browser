// Windows backend (CNG). Not compiled on other platforms.
#include "aes_gcm.h"

#include <windows.h>
#include <bcrypt.h>

#include <memory>

#ifndef NT_SUCCESS
#define NT_SUCCESS(status) (((NTSTATUS)(status)) >= 0)
#endif

namespace dmu::privacy {

namespace {
constexpr ULONG TagSize = 16;
constexpr ULONG IvSize = 12;
constexpr ULONG KeySize = 32;

class Provider {
public:
    Provider()
    {
        if (!NT_SUCCESS(BCryptOpenAlgorithmProvider(&alg_, BCRYPT_AES_ALGORITHM, nullptr, 0))) { alg_ = nullptr; return; }
        if (!NT_SUCCESS(BCryptSetProperty(alg_, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t *>(BCRYPT_CHAIN_MODE_GCM)),
                                          sizeof(BCRYPT_CHAIN_MODE_GCM), 0))) {
            BCryptCloseAlgorithmProvider(alg_, 0);
            alg_ = nullptr;
        }
    }
    ~Provider()
    {
        if (key_) BCryptDestroyKey(key_);
        if (alg_) BCryptCloseAlgorithmProvider(alg_, 0);
    }
    Provider(const Provider &) = delete;
    Provider &operator=(const Provider &) = delete;

    bool setKey(const QByteArray &key)
    {
        return alg_ && NT_SUCCESS(BCryptGenerateSymmetricKey(alg_, &key_, nullptr, 0,
                   reinterpret_cast<PUCHAR>(const_cast<char *>(key.constData())), static_cast<ULONG>(key.size()), 0));
    }
    BCRYPT_KEY_HANDLE key() const { return key_; }

private:
    BCRYPT_ALG_HANDLE alg_{nullptr};
    BCRYPT_KEY_HANDLE key_{nullptr};
};

struct AuthInfo {
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    AuthInfo(QByteArray &iv, const QByteArray &aad, QByteArray &tag)
    {
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce = reinterpret_cast<PUCHAR>(iv.data());
        info.cbNonce = static_cast<ULONG>(iv.size());
        info.pbAuthData = aad.isEmpty() ? nullptr : reinterpret_cast<PUCHAR>(const_cast<char *>(aad.constData()));
        info.cbAuthData = static_cast<ULONG>(aad.size());
        info.pbTag = reinterpret_cast<PUCHAR>(tag.data());
        info.cbTag = TagSize;
    }
};
} // namespace

std::optional<QByteArray> aesGcmSeal(const QByteArray &key, const QByteArray &ivIn, const QByteArray &aad, const QByteArray &plain)
{
    if (key.size() != static_cast<int>(KeySize) || ivIn.size() != static_cast<int>(IvSize)) return std::nullopt;
    Provider provider;
    if (!provider.setKey(key)) return std::nullopt;
    QByteArray iv = ivIn;
    QByteArray tag(TagSize, Qt::Uninitialized);
    AuthInfo auth(iv, aad, tag);
    QByteArray cipher(plain.size(), Qt::Uninitialized);
    ULONG written = 0;
    if (!NT_SUCCESS(BCryptEncrypt(provider.key(), reinterpret_cast<PUCHAR>(const_cast<char *>(plain.constData())),
                                  static_cast<ULONG>(plain.size()), &auth.info, nullptr, 0,
                                  reinterpret_cast<PUCHAR>(cipher.data()), static_cast<ULONG>(cipher.size()), &written, 0))) {
        return std::nullopt;
    }
    cipher.resize(static_cast<qsizetype>(written));
    return cipher + tag;
}

std::optional<QByteArray> aesGcmOpen(const QByteArray &key, const QByteArray &ivIn, const QByteArray &aad, const QByteArray &sealed)
{
    if (key.size() != static_cast<int>(KeySize) || ivIn.size() != static_cast<int>(IvSize) || sealed.size() < static_cast<int>(TagSize)) {
        return std::nullopt;
    }
    Provider provider;
    if (!provider.setKey(key)) return std::nullopt;
    QByteArray iv = ivIn;
    QByteArray cipher = sealed.left(sealed.size() - TagSize);
    QByteArray tag = sealed.right(TagSize);
    AuthInfo auth(iv, aad, tag);
    QByteArray plain(cipher.size(), Qt::Uninitialized);
    ULONG written = 0;
    if (!NT_SUCCESS(BCryptDecrypt(provider.key(), reinterpret_cast<PUCHAR>(cipher.data()), static_cast<ULONG>(cipher.size()), &auth.info,
                                  nullptr, 0, reinterpret_cast<PUCHAR>(plain.data()), static_cast<ULONG>(plain.size()), &written, 0))) {
        return std::nullopt;
    }
    plain.resize(static_cast<qsizetype>(written));
    return plain;
}

} // namespace dmu::privacy
