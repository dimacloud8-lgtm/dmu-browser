#include "permission_prompter.h"

#include "data/permission_store.h"

#include <QCheckBox>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QWebEnginePage>

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QWebEnginePermission>
#endif

namespace dmu {

namespace {
constexpr qint64 TemporaryGrantMs = 3600000;
} // namespace

namespace {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
QString keyFor(QWebEnginePermission::PermissionType type)
{
    using T = QWebEnginePermission::PermissionType;
    switch (type) {
    case T::Notifications: return QStringLiteral("notifications");
    case T::Geolocation: return QStringLiteral("geolocation");
    case T::MediaAudioCapture: return QStringLiteral("microphone");
    case T::MediaVideoCapture: return QStringLiteral("camera");
    case T::MediaAudioVideoCapture: return QStringLiteral("camera+microphone");
    case T::MouseLock: return QStringLiteral("mouselock");
    case T::DesktopVideoCapture: return QStringLiteral("screen");
    case T::DesktopAudioVideoCapture: return QStringLiteral("screen+audio");
    case T::ClipboardReadWrite: return QStringLiteral("clipboard");
    default: return QStringLiteral("other");
    }
}

QString describe(QWebEnginePermission::PermissionType type)
{
    using T = QWebEnginePermission::PermissionType;
    switch (type) {
    case T::Notifications: return QStringLiteral("сповіщення");
    case T::Geolocation: return QStringLiteral("геолокацію");
    case T::MediaAudioCapture: return QStringLiteral("мікрофон");
    case T::MediaVideoCapture: return QStringLiteral("камеру");
    case T::MediaAudioVideoCapture: return QStringLiteral("камеру та мікрофон");
    case T::MouseLock: return QStringLiteral("блокування курсора");
    case T::DesktopVideoCapture: return QStringLiteral("запис екрана");
    case T::DesktopAudioVideoCapture: return QStringLiteral("запис екрана та звуку");
    case T::ClipboardReadWrite: return QStringLiteral("читання та запис буфера обміну");
    default: return QStringLiteral("доступ до функції браузера");
    }
}
#else
QString keyFor(QWebEnginePage::Feature feature)
{
    switch (feature) {
    case QWebEnginePage::Notifications: return QStringLiteral("notifications");
    case QWebEnginePage::Geolocation: return QStringLiteral("geolocation");
    case QWebEnginePage::MediaAudioCapture: return QStringLiteral("microphone");
    case QWebEnginePage::MediaVideoCapture: return QStringLiteral("camera");
    case QWebEnginePage::MediaAudioVideoCapture: return QStringLiteral("camera+microphone");
    case QWebEnginePage::MouseLock: return QStringLiteral("mouselock");
    case QWebEnginePage::DesktopVideoCapture: return QStringLiteral("screen");
    case QWebEnginePage::DesktopAudioVideoCapture: return QStringLiteral("screen+audio");
    default: return QStringLiteral("other");
    }
}

QString describe(QWebEnginePage::Feature feature)
{
    switch (feature) {
    case QWebEnginePage::Notifications: return QStringLiteral("сповіщення");
    case QWebEnginePage::Geolocation: return QStringLiteral("геолокацію");
    case QWebEnginePage::MediaAudioCapture: return QStringLiteral("мікрофон");
    case QWebEnginePage::MediaVideoCapture: return QStringLiteral("камеру");
    case QWebEnginePage::MediaAudioVideoCapture: return QStringLiteral("камеру та мікрофон");
    case QWebEnginePage::MouseLock: return QStringLiteral("блокування курсора");
    case QWebEnginePage::DesktopVideoCapture: return QStringLiteral("запис екрана");
    case QWebEnginePage::DesktopAudioVideoCapture: return QStringLiteral("запис екрана та звуку");
    default: return QStringLiteral("доступ до функції браузера");
    }
}
#endif
} // namespace

PermissionPrompter::PermissionPrompter(QWidget *dialogParent, QObject *parent)
    : QObject(parent), dialogParent_(dialogParent) {}

void PermissionPrompter::attach(QWebEnginePage *page)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    connect(page, &QWebEnginePage::permissionRequested, this,
            [this](QWebEnginePermission permission) {
        handle(permission.origin(), keyFor(permission.permissionType()), describe(permission.permissionType()),
            [permission](bool allow) mutable {
                allow ? permission.grant() : permission.deny();
            });
    });
#else
    QPointer<QWebEnginePage> guard(page);
    connect(page, &QWebEnginePage::featurePermissionRequested, this,
            [this, guard](const QUrl &origin, QWebEnginePage::Feature feature) {
        handle(origin, keyFor(feature), describe(feature), [guard, origin, feature](bool allow) {
            if (!guard) return;
            guard->setFeaturePermission(
                origin, feature,
                allow ? QWebEnginePage::PermissionGrantedByUser
                      : QWebEnginePage::PermissionDeniedByUser);
        });
    });
#endif
}

void PermissionPrompter::handle(const QUrl &origin, const QString &key, const QString &what,
                                std::function<void(bool)> decide)
{
    // A remembered answer for this site and permission is applied without asking.
    if (store_) {
        switch (store_->decision(origin, key)) {
        case PermissionDecision::Allow:
            store_->touch(origin, key);
            decide(true);
            return;
        case PermissionDecision::Deny: decide(false); return;
        case PermissionDecision::Ask: break;
        }
    }
    ask(origin, key, what, [this, origin, key, decide = std::move(decide)](bool allow, bool remember, bool temporary) {
        if (store_ && allow && temporary) {
            store_->allowTemporarily(origin, key, TemporaryGrantMs);
        } else if (remember && store_) {
            store_->set(origin, key, allow ? PermissionDecision::Allow : PermissionDecision::Deny);
        }
        decide(allow);
    });
}

void PermissionPrompter::ask(const QUrl &origin, const QString &key, const QString &what,
                             std::function<void(bool, bool, bool)> decide)
{
    auto *box = new QMessageBox(
        QMessageBox::Question, QStringLiteral("Дозвіл для сайту"),
        QStringLiteral("Сайт %1 запитує доступ: %2.")
            .arg(origin.host().isEmpty() ? origin.toString() : origin.host(), what),
        QMessageBox::NoButton, dialogParent_);
    box->setAttribute(Qt::WA_DeleteOnClose);
    QCheckBox *remember = nullptr;
    if (store_) {
        remember = new QCheckBox(PermissionStore::canRememberAllow(key)
            ? QStringLiteral("Запам'ятати відповідь для цього сайту")
            : QStringLiteral("Запам'ятати, якщо заборонити (дозвіл на це не зберігається)"));
        box->setCheckBox(remember);
    }
    QPushButton *deny = box->addButton(QStringLiteral("Заборонити"), QMessageBox::RejectRole);
    // A time-limited grant is offered for sensors only.
    static const QStringList sensors{"camera", "microphone", "camera+microphone", "geolocation"};
    QPushButton *temporary = store_ && sensors.contains(key)
        ? box->addButton(QStringLiteral("На 1 годину"), QMessageBox::AcceptRole) : nullptr;
    QPushButton *allow = box->addButton(QStringLiteral("Дозволити"), QMessageBox::AcceptRole);
    box->setDefaultButton(deny);
    box->setEscapeButton(deny);

    connect(box, &QDialog::finished, this,
            [box, allow, temporary, remember, decide = std::move(decide)](int) {
        const bool isTemporary = temporary && box->clickedButton() == temporary;
        decide(box->clickedButton() == allow || isTemporary, remember && remember->isChecked(), isTemporary);
    });
    box->open();
}

} // namespace dmu
