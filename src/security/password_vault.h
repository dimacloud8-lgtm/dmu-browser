#pragma once

#include <QByteArray>
#include <QDialog>
#include <QJsonArray>
#include <QString>

class QLineEdit;
class QTableWidget;

namespace dmu {

// Windows-only vault: entries are encrypted with DPAPI, with additional
// entropy derived from a master password (PBKDF2-SHA256). Entries live in
// memory only while the vault is unlocked.
class PasswordVault final : public QDialog
{
    Q_OBJECT

public:
    explicit PasswordVault(QString storagePath, QWidget *parent = nullptr);
    ~PasswordVault() override;

    static bool isSupported();
    static QString generatePassword(int length = 20);

    // Prompts for (or creates) the master password. Returns false on cancel
    // or repeated failure.
    bool unlock();
    void lock();
    bool isUnlocked() const { return unlocked_; }

private:
    enum class LoadResult { Ok, WrongPassword, Corrupt };

    bool establishMasterPassword();
    bool createVault();
    LoadResult loadWith(const QString &masterPassword);
    bool saveEntries();
    QByteArray deriveEntropy(const QString &masterPassword,
                             const QByteArray &salt) const;

    void addEntry();
    void showAudit();
    void exportEncrypted();
    void importEncrypted();
    void removeSelectedEntry();
    void copySelected(const QString &field);
    void refreshTable();
    void copyToClipboardTemporarily(const QString &text);

    QString path_;
    QJsonArray entries_;
    QByteArray salt_;
    QByteArray entropy_;
    bool unlocked_{false};

    QLineEdit *siteInput_{};
    QLineEdit *usernameInput_{};
    QLineEdit *passwordInput_{};
    QTableWidget *table_{};
};

} // namespace dmu
