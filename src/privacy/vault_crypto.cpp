#include "vault_crypto.h"

#include "core/url_utils.h"
#include "privacy/aes_gcm.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPasswordDigestor>
#include <QRandomGenerator>

namespace dmu::privacy::vault_crypto {

namespace {
const QByteArray Aad = QByteArrayLiteral("dmu-vault-v1");

QByteArray randomBytes(int size)
{
    QByteArray bytes(size, Qt::Uninitialized);
    QRandomGenerator *generator = QRandomGenerator::system();
    for (int i = 0; i < size; ++i) bytes[i] = static_cast<char>(generator->bounded(256));
    return bytes;
}

QByteArray deriveKey(const QString &passphrase, const QByteArray &salt, int iterations)
{
    return QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha256, passphrase.toUtf8(), salt, iterations, 32);
}

QByteArray decodeB64(const QJsonValue &value, bool *ok)
{
    const QByteArray text = value.toString().toLatin1();
    const auto decoded = QByteArray::fromBase64Encoding(text, QByteArray::Base64Encoding | QByteArray::AbortOnBase64DecodingErrors);
    *ok = decoded.decodingStatus == QByteArray::Base64DecodingStatus::Ok && !text.isEmpty();
    return decoded.decoded;
}
} // namespace

QString exportVault(const QList<VaultItem> &items, const QString &passphrase, int iterations, const QByteArray &saltIn, const QByteArray &ivIn)
{
    if (passphrase.size() < MinPassphrase || iterations < MinIterations || iterations > MaxIterations) return {};
    const QByteArray salt = saltIn.isEmpty() ? randomBytes(16) : saltIn;
    const QByteArray iv = ivIn.isEmpty() ? randomBytes(12) : ivIn;

    QJsonArray array;
    for (const VaultItem &item : items) {
        array.append(QJsonObject{{"host", item.host}, {"user", item.username}, {"pass", item.password},
                                 {"time", static_cast<double>(item.timeMillis)}});
    }
    const QByteArray plain = QJsonDocument(QJsonObject{{"items", array}}).toJson(QJsonDocument::Compact);
    const auto sealed = aesGcmSeal(deriveKey(passphrase, salt, iterations), iv, Aad, plain);
    if (!sealed) return {};
    const auto b64 = [](const QByteArray &data) { return QString::fromLatin1(data.toBase64()); };
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"format", "dmu-vault"}, {"v", 1}, {"kdf", "PBKDF2-HMAC-SHA256"},
                                                       {"iter", iterations}, {"salt", b64(salt)}, {"iv", b64(iv)},
                                                       {"ct", b64(*sealed)}})
                                 .toJson(QJsonDocument::Compact));
}

ImportResult importVault(const QByteArray &text, const QString &passphrase)
{
    if (text.size() > MaxFileBytes) return Invalid{QStringLiteral("Файл завеликий")};
    const QJsonDocument document = QJsonDocument::fromJson(text);
    const QJsonObject o = document.object();
    if (!document.isObject() || o.value("format").toString() != QLatin1String("dmu-vault")) {
        return Invalid{QStringLiteral("Це не файл сховища DMU")};
    }
    if (o.value("v").toInt(-1) != 1) return Invalid{QStringLiteral("Непідтримувана версія файлу")};
    const int iterations = o.value("iter").toInt(0);
    if (iterations < MinIterations || iterations > MaxIterations) return Invalid{QStringLiteral("Некоректні параметри ключа")};
    bool okSalt = false, okIv = false, okCt = false;
    const QByteArray salt = decodeB64(o.value("salt"), &okSalt);
    const QByteArray iv = decodeB64(o.value("iv"), &okIv);
    const QByteArray ct = decodeB64(o.value("ct"), &okCt);
    if (!okSalt || !okIv || !okCt || salt.size() != 16 || iv.size() != 12 || ct.size() < 16) {
        return Invalid{QStringLiteral("Пошкоджений файл")};
    }
    const auto plain = aesGcmOpen(deriveKey(passphrase, salt, iterations), iv, Aad, ct);
    if (!plain) return WrongPassphrase{};
    const QJsonDocument content = QJsonDocument::fromJson(*plain);
    if (!content.isObject() || !content.object().value("items").isArray()) {
        return Invalid{QStringLiteral("Порожній або пошкоджений вміст")};
    }
    const QJsonArray list = content.object().value("items").toArray();
    if (list.size() > MaxItems) return Invalid{QStringLiteral("Забагато записів")};
    QList<VaultItem> items;
    for (const QJsonValue &value : list) {
        const QJsonObject e = value.toObject();
        const QString host = url::normalizeHost(e.value("host").toString());
        if (host.isEmpty()) continue;
        items.append({host, e.value("user").toString(), e.value("pass").toString(),
                      static_cast<qint64>(e.value("time").toDouble())});
    }
    return items;
}

} // namespace dmu::privacy::vault_crypto
