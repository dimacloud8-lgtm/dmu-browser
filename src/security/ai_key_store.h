#pragma once

#include <QString>
#include <optional>

namespace dmu::ai {

// Сховище API-ключа користувача: файл, зашифрований Windows DPAPI (прив'язаний до облікового запису Windows).
// Ключ ніколи не повертається в інтерфейс повністю, лише маскою (див. key::mask).
class KeyStore {
public:
    explicit KeyStore(QString path) : path_(std::move(path)) {}

    bool has() const;
    // Зберігає ключ, якщо він схожий на ключ Anthropic. false — некоректний ключ, DPAPI недоступний або помилка запису.
    bool save(const QString &key) const;
    std::optional<QString> load() const;
    bool remove() const;

private:
    QString path_;
};

} // namespace dmu::ai
