#include "aes_gcm.h"

#include <openssl/evp.h>

#include <memory>

namespace dmu::privacy {

namespace {
struct CtxDeleter {
    void operator()(EVP_CIPHER_CTX *ctx) const { EVP_CIPHER_CTX_free(ctx); }
};
using Ctx = std::unique_ptr<EVP_CIPHER_CTX, CtxDeleter>;
constexpr int TagSize = 16;
constexpr int IvSize = 12;
constexpr int KeySize = 32;
} // namespace

std::optional<QByteArray> aesGcmSeal(const QByteArray &key, const QByteArray &iv, const QByteArray &aad, const QByteArray &plain)
{
    if (key.size() != KeySize || iv.size() != IvSize) return std::nullopt;
    Ctx ctx(EVP_CIPHER_CTX_new());
    if (!ctx || EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1) return std::nullopt;
    EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, IvSize, nullptr);
    if (EVP_EncryptInit_ex(ctx.get(), nullptr, nullptr, reinterpret_cast<const unsigned char *>(key.constData()),
                           reinterpret_cast<const unsigned char *>(iv.constData())) != 1) return std::nullopt;
    int len = 0;
    if (!aad.isEmpty() && EVP_EncryptUpdate(ctx.get(), nullptr, &len, reinterpret_cast<const unsigned char *>(aad.constData()),
                                            static_cast<int>(aad.size())) != 1) return std::nullopt;
    QByteArray out(plain.size() + TagSize, Qt::Uninitialized);
    int total = 0;
    if (!plain.isEmpty()) {
        if (EVP_EncryptUpdate(ctx.get(), reinterpret_cast<unsigned char *>(out.data()), &len,
                              reinterpret_cast<const unsigned char *>(plain.constData()), static_cast<int>(plain.size())) != 1) return std::nullopt;
        total = len;
    }
    if (EVP_EncryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char *>(out.data()) + total, &len) != 1) return std::nullopt;
    total += len;
    if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, TagSize, out.data() + total) != 1) return std::nullopt;
    out.resize(total + TagSize);
    return out;
}

std::optional<QByteArray> aesGcmOpen(const QByteArray &key, const QByteArray &iv, const QByteArray &aad, const QByteArray &sealed)
{
    if (key.size() != KeySize || iv.size() != IvSize || sealed.size() < TagSize) return std::nullopt;
    const int cipherLen = static_cast<int>(sealed.size()) - TagSize;
    Ctx ctx(EVP_CIPHER_CTX_new());
    if (!ctx || EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, nullptr, nullptr) != 1) return std::nullopt;
    EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_IVLEN, IvSize, nullptr);
    if (EVP_DecryptInit_ex(ctx.get(), nullptr, nullptr, reinterpret_cast<const unsigned char *>(key.constData()),
                           reinterpret_cast<const unsigned char *>(iv.constData())) != 1) return std::nullopt;
    int len = 0;
    if (!aad.isEmpty() && EVP_DecryptUpdate(ctx.get(), nullptr, &len, reinterpret_cast<const unsigned char *>(aad.constData()),
                                            static_cast<int>(aad.size())) != 1) return std::nullopt;
    QByteArray out(cipherLen, Qt::Uninitialized);
    int total = 0;
    if (cipherLen > 0) {
        if (EVP_DecryptUpdate(ctx.get(), reinterpret_cast<unsigned char *>(out.data()), &len,
                              reinterpret_cast<const unsigned char *>(sealed.constData()), cipherLen) != 1) return std::nullopt;
        total = len;
    }
    QByteArray tag = sealed.right(TagSize);
    if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, TagSize, tag.data()) != 1) return std::nullopt;
    if (EVP_DecryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char *>(out.data()) + total, &len) != 1) return std::nullopt;
    out.resize(total + len);
    return out;
}

} // namespace dmu::privacy
