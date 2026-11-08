#include "password_vault.h"

#include "core/json_io.h"
#include "dpapi.h"

#include <QCheckBox>
#include <QClipboard>
#include <QCryptographicHash>
#include <QFile>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QPasswordDigestor>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <string>

namespace dmu {

namespace {
const QByteArray Magic = QByteArrayLiteral("DMUV2");
constexpr int SaltSize = 16;
constexpr int Pbkdf2Iterations = 200000;
constexpr int KeySize = 32;
constexpr int MinimumMasterLength = 8;
constexpr int ClipboardClearMs = 20000;
constexpr int MaxUnlockAttempts = 3;

bool hasMagic(const QByteArray &data)
{
    return data.size() > Magic.size() + SaltSize && data.startsWith(Magic);
}

QByteArray randomBytes(int count)
{
    QByteArray bytes(count, Qt::Uninitialized);
    for (char &byte : bytes) {
        byte = static_cast<char>(QRandomGenerator::system()->bounded(256));
    }
    return bytes;
}

std::string toBuffer(const QByteArray &bytes)
{
    return std::string(bytes.constData(), static_cast<size_t>(bytes.size()));
}

QByteArray fromBuffer(const std::string &buffer)
{
    return QByteArray(buffer.data(), static_cast<qsizetype>(buffer.size()));
}
} // namespace

bool PasswordVault::isSupported() { return dpapi::isAvailable(); }

QString PasswordVault::generatePassword(int length)
{
    static const QString alphabet = QStringLiteral(
        "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789!@#$%^&*-_=+?");
    QString result;
    result.reserve(length);
    for (int i = 0; i < length; ++i) {
        result.append(alphabet.at(static_cast<qsizetype>(
            QRandomGenerator::system()->bounded(alphabet.size()))));
    }
    return result;
}

PasswordVault::PasswordVault(QString storagePath, QWidget *parent)
    : QDialog(parent), path_(std::move(storagePath))
{
    setWindowTitle(QStringLiteral("DMU Password Vault"));
    resize(680, 520);

    auto *layout = new QVBoxLayout(this);
    auto *description = new QLabel(QStringLiteral(
        "Записи шифруються DPAPI (обліковий запис Windows) із додатковим "
        "ключем з майстер-пароля (PBKDF2-SHA256). Не синхронізується між "
        "пристроями. Майстер-пароль відновити неможливо."), this);
    description->setWordWrap(true);
    layout->addWidget(description);

    auto *form = new QFormLayout;
    siteInput_ = new QLineEdit(this);
    usernameInput_ = new QLineEdit(this);
    passwordInput_ = new QLineEdit(this);
    passwordInput_->setEchoMode(QLineEdit::Password);
    auto *showPassword = new QCheckBox(QStringLiteral("Показати пароль"), this);
    auto *generate = new QPushButton(QStringLiteral("Згенерувати"), this);
    auto *passwordRow = new QHBoxLayout;
    passwordRow->addWidget(passwordInput_, 1);
    passwordRow->addWidget(generate);
    form->addRow(QStringLiteral("Сайт"), siteInput_);
    form->addRow(QStringLiteral("Логін"), usernameInput_);
    form->addRow(QStringLiteral("Пароль"), passwordRow);
    form->addRow(QString(), showPassword);
    layout->addLayout(form);

    auto *add = new QPushButton(QStringLiteral("Додати запис"), this);
    layout->addWidget(add);

    table_ = new QTableWidget(0, 2, this);
    table_->setHorizontalHeaderLabels({QStringLiteral("Сайт"), QStringLiteral("Логін")});
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(table_, 1);

    auto *actions = new QHBoxLayout;
    auto *copyUser = new QPushButton(QStringLiteral("Копіювати логін"), this);
    auto *copyPassword = new QPushButton(QStringLiteral("Копіювати пароль (20 с)"), this);
    auto *remove = new QPushButton(QStringLiteral("Видалити"), this);
    actions->addWidget(copyUser);
    actions->addWidget(copyPassword);
    actions->addStretch(1);
    actions->addWidget(remove);
    layout->addLayout(actions);

    connect(add, &QPushButton::clicked, this, &PasswordVault::addEntry);
    connect(remove, &QPushButton::clicked, this, &PasswordVault::removeSelectedEntry);
    connect(copyUser, &QPushButton::clicked, this, [this] { copySelected("username"); });
    connect(copyPassword, &QPushButton::clicked, this, [this] { copySelected("password"); });
    connect(generate, &QPushButton::clicked, this, [this, showPassword] {
        passwordInput_->setText(generatePassword());
        showPassword->setChecked(true);
    });
    connect(showPassword, &QCheckBox::toggled, this, [this](bool visible) {
        passwordInput_->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
    });
}

PasswordVault::~PasswordVault() { lock(); }

QByteArray PasswordVault::deriveEntropy(const QString &masterPassword,
                                        const QByteArray &salt) const
{
    return QPasswordDigestor::deriveKeyPbkdf2(
        QCryptographicHash::Sha256, masterPassword.toUtf8(), salt,
        Pbkdf2Iterations, KeySize);
}

bool PasswordVault::unlock()
{
    if (unlocked_) return true;
    if (!isSupported()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral(
            "Сховище паролів доступне лише у Windows."));
        return false;
    }

    QFile file(path_);
    if (!file.exists()) return createVault();

    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::critical(this, windowTitle(), QStringLiteral(
            "Не вдалося відкрити файл сховища."));
        return false;
    }
    const QByteArray raw = file.readAll();
    file.close();

    if (!hasMagic(raw)) {
        // Legacy v0.7 format: DPAPI without master password.
        std::string plain;
        if (!dpapi::unprotect(toBuffer(raw), {}, plain)) {
            QMessageBox::critical(this, windowTitle(), QStringLiteral(
                "Не вдалося розшифрувати сховище (інший обліковий запис або "
                "пошкоджений файл)."));
            return false;
        }
        const QJsonDocument document = QJsonDocument::fromJson(fromBuffer(plain));
        if (!document.isArray()) return false;
        entries_ = document.array();
        QMessageBox::information(this, windowTitle(), QStringLiteral(
            "Сховище створене старою версією. Встановіть майстер-пароль для "
            "міграції на новий формат."));
        // Without a master password the entries would be re-saved in a
        // format that cannot be read back, so migration is mandatory.
        if (!establishMasterPassword() || !saveEntries()) {
            entries_ = QJsonArray();
            entropy_.fill('\0');
            entropy_.clear();
            QMessageBox::warning(this, windowTitle(), QStringLiteral(
                "Міграцію не завершено. Сховище залишилось у старому форматі."));
            return false;
        }
        unlocked_ = true;
        refreshTable();
        return true;
    }

    for (int attempt = 0; attempt < MaxUnlockAttempts; ++attempt) {
        bool accepted = false;
        const QString master = QInputDialog::getText(
            this, windowTitle(), QStringLiteral("Майстер-пароль:"),
            QLineEdit::Password, {}, &accepted);
        if (!accepted) return false;

        switch (loadWith(master)) {
        case LoadResult::Ok:
            unlocked_ = true;
            refreshTable();
            return true;
        case LoadResult::WrongPassword:
            QMessageBox::warning(this, windowTitle(), QStringLiteral(
                "Невірний майстер-пароль або файл створено іншим обліковим "
                "записом Windows."));
            break;
        case LoadResult::Corrupt:
            QMessageBox::critical(this, windowTitle(), QStringLiteral(
                "Файл сховища пошкоджений."));
            return false;
        }
    }
    return false;
}

bool PasswordVault::establishMasterPassword()
{
    QString master;
    while (true) {
        bool accepted = false;
        master = QInputDialog::getText(
            this, windowTitle(),
            QStringLiteral("Новий майстер-пароль (мінімум %1 символів):")
                .arg(MinimumMasterLength),
            QLineEdit::Password, {}, &accepted);
        if (!accepted) return false;
        if (master.size() < MinimumMasterLength) {
            QMessageBox::warning(this, windowTitle(), QStringLiteral("Пароль закороткий."));
            continue;
        }
        const QString repeat = QInputDialog::getText(
            this, windowTitle(), QStringLiteral("Повторіть майстер-пароль:"),
            QLineEdit::Password, {}, &accepted);
        if (!accepted) return false;
        if (repeat == master) break;
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Паролі не збігаються."));
    }

    salt_ = randomBytes(SaltSize);
    entropy_ = deriveEntropy(master, salt_);
    return true;
}

bool PasswordVault::createVault()
{
    if (!establishMasterPassword()) return false;
    entries_ = QJsonArray();
    if (!saveEntries()) {
        QMessageBox::critical(this, windowTitle(), QStringLiteral(
            "Не вдалося створити сховище."));
        return false;
    }
    unlocked_ = true;
    refreshTable();
    return true;
}

PasswordVault::LoadResult PasswordVault::loadWith(const QString &masterPassword)
{
    QFile file(path_);
    if (!file.open(QIODevice::ReadOnly)) return LoadResult::Corrupt;
    const QByteArray raw = file.readAll();
    if (!hasMagic(raw)) return LoadResult::Corrupt;

    const QByteArray salt = raw.mid(Magic.size(), SaltSize);
    const QByteArray blob = raw.mid(Magic.size() + SaltSize);
    const QByteArray entropy = deriveEntropy(masterPassword, salt);

    std::string plain;
    if (!dpapi::unprotect(toBuffer(blob), toBuffer(entropy), plain)) {
        return LoadResult::WrongPassword;
    }
    const QJsonDocument document = QJsonDocument::fromJson(fromBuffer(plain));
    std::fill(plain.begin(), plain.end(), '\0');
    if (!document.isArray()) return LoadResult::Corrupt;

    entries_ = document.array();
    salt_ = salt;
    entropy_ = entropy;
    return LoadResult::Ok;
}

bool PasswordVault::saveEntries()
{
    std::string plain = toBuffer(QJsonDocument(entries_).toJson(QJsonDocument::Compact));
    std::string encrypted;
    const bool protectedOk = dpapi::protect(plain, toBuffer(entropy_), encrypted);
    std::fill(plain.begin(), plain.end(), '\0');
    if (!protectedOk) return false;

    QSaveFile file(path_);
    if (!file.open(QIODevice::WriteOnly)) return false;
    const QByteArray payload = Magic + salt_ + fromBuffer(encrypted);
    if (file.write(payload) != payload.size()) {
        file.cancelWriting();
        return false;
    }
    return file.commit();
}

void PasswordVault::lock()
{
    entries_ = QJsonArray();
    entropy_.fill('\0');
    entropy_.clear();
    unlocked_ = false;
    if (table_) table_->setRowCount(0);
    if (passwordInput_) passwordInput_->clear();
}

void PasswordVault::addEntry()
{
    const QString site = siteInput_->text().trimmed();
    const QString username = usernameInput_->text().trimmed();
    const QString password = passwordInput_->text();
    if (site.isEmpty() || username.isEmpty() || password.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral(
            "Заповніть сайт, логін і пароль."));
        return;
    }

    entries_.append(QJsonObject{{"site", site}, {"username", username},
                                {"password", password}});
    if (!saveEntries()) {
        entries_.removeLast();
        QMessageBox::critical(this, windowTitle(), QStringLiteral(
            "Не вдалося зберегти запис."));
        return;
    }
    siteInput_->clear();
    usernameInput_->clear();
    passwordInput_->clear();
    refreshTable();
}

void PasswordVault::removeSelectedEntry()
{
    const int row = table_->currentRow();
    if (row < 0 || row >= entries_.size()) return;

    const QJsonValue backup = entries_.at(row);
    entries_.removeAt(row);
    if (!saveEntries()) {
        entries_.insert(row, backup);
        QMessageBox::critical(this, windowTitle(), QStringLiteral(
            "Не вдалося зберегти зміни."));
        return;
    }
    refreshTable();
}

void PasswordVault::copySelected(const QString &field)
{
    const int row = table_->currentRow();
    if (row < 0 || row >= entries_.size()) return;
    copyToClipboardTemporarily(entries_.at(row).toObject().value(field).toString());
}

void PasswordVault::copyToClipboardTemporarily(const QString &text)
{
    QClipboard *clipboard = QGuiApplication::clipboard();
    auto *mime = new QMimeData;
    mime->setText(text);
#ifdef Q_OS_WIN
    // Keeps the secret out of Windows clipboard history and cloud sync.
    const QString excludeFormat = QStringLiteral(
        "application/x-qt-windows-mime;value=\"ExcludeClipboardContentFromMonitorProcessing\"");
    mime->setData(excludeFormat, QByteArray(4, '\0'));
    mime->setData(QStringLiteral("application/x-qt-windows-mime;value=\"CanIncludeInClipboardHistory\""),
                  QByteArray(4, '\0'));
    mime->setData(QStringLiteral("application/x-qt-windows-mime;value=\"CanUploadToCloudClipboard\""),
                  QByteArray(4, '\0'));
#endif
    clipboard->setMimeData(mime);
    QTimer::singleShot(ClipboardClearMs, qApp, [clipboard, text] {
        if (clipboard->text() == text) clipboard->clear();
    });
}

void PasswordVault::refreshTable()
{
    table_->setRowCount(static_cast<int>(entries_.size()));
    for (qsizetype row = 0; row < entries_.size(); ++row) {
        const QJsonObject entry = entries_.at(row).toObject();
        table_->setItem(static_cast<int>(row), 0,
                        new QTableWidgetItem(entry.value("site").toString()));
        table_->setItem(static_cast<int>(row), 1,
                        new QTableWidgetItem(entry.value("username").toString()));
    }
}

} // namespace dmu
