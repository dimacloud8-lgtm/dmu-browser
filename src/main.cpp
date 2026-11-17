#include "core/app_info.h"
#include "core/file_utils.h"
#include "core/instance_channel.h"
#include "ui/theme.h"
#include "core/launch_options.h"
#include "core/policy.h"
#include "ui/browser_window.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>

namespace {
constexpr int ExitPolicyError = 2;
constexpr int ExitForbiddenMode = 3;
constexpr int ExitProfileBusy = 4;

// Chromium reads its switches only at WebEngine start-up, so they are
// exported (quoted, one token each) before QApplication exists. Switches
// already present in the environment are preserved.
void exportChromiumFlags(const QStringList &flags)
{
    QStringList tokens;
    const QString existing = qEnvironmentVariable("QTWEBENGINE_CHROMIUM_FLAGS");
    if (!existing.isEmpty()) tokens << existing;
    for (const QString &flag : flags) {
        tokens << (flag.contains(QLatin1Char(' '))
                       ? QLatin1Char('"') + flag + QLatin1Char('"') : flag);
    }
    qputenv("QTWEBENGINE_CHROMIUM_FLAGS", tokens.join(QLatin1Char(' ')).toUtf8());
}

QStringList commandLineArguments(int argc, char *argv[])
{
    QStringList result;
    for (int i = 1; i < argc; ++i) result.append(QString::fromLocal8Bit(argv[i]));
    return result;
}

void showFatal(const QString &text)
{
    QMessageBox::critical(nullptr, dmu::appName(), text);
}
} // namespace

int main(int argc, char *argv[])
{
    const dmu::LaunchOptions options =
        dmu::parseLaunchOptions(commandLineArguments(argc, argv));
    exportChromiumFlags(dmu::buildChromiumFlags(options));

    // Required by Qt WebEngine when the GL context is shared between views.
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);

    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(dmu::appName());
    QCoreApplication::setOrganizationName(QStringLiteral("DMU"));
    QCoreApplication::setApplicationVersion(dmu::appVersion());
    dmu::theme::initialize();
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/dmu.png")));

    const dmu::PolicyLoadResult loaded = dmu::loadPolicy(dmu::defaultPolicyPath());
    if (!loaded.error.isEmpty()) {
        showFatal(QStringLiteral("Файл політики некоректний, запуск заблоковано:\n%1")
                      .arg(loaded.error));
        return ExitPolicyError;
    }
    if ((options.tor && !loaded.policy.allowTor)
        || (options.privateMode && !loaded.policy.allowPrivateWindow)) {
        showFatal(QStringLiteral("Цей режим заборонений політикою організації."));
        return ExitForbiddenMode;
    }
    if (!options.warnings.isEmpty()) {
        QMessageBox::warning(nullptr, dmu::appName(),
                             options.warnings.join(QLatin1Char('\n')));
    }

    const QString dataRoot = dmu::resolveDataRoot(
        QCoreApplication::applicationDirPath(),
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));

    // One process per persistent profile: Chromium storage is not shareable.
    QLockFile profileLock(dataRoot + QStringLiteral("/profiles/") + options.profile
                          + QStringLiteral("/profile.lock"));
    if (!options.isEphemeral()) {
        QDir().mkpath(QFileInfo(profileLock.fileName()).absolutePath());
        if (!profileLock.tryLock(200)) {
            // The profile belongs to a running DMU: hand the URLs over to it.
            if (dmu::InstanceChannel::forward(options.profile, options.urls)) return 0;
            showFatal(QStringLiteral("Профіль «%1» уже використовується іншим вікном DMU.")
                          .arg(options.profile));
            return ExitProfileBusy;
        }
    }

    dmu::BrowserWindow window(options, loaded.policy, dataRoot);
    dmu::InstanceChannel channel;
    if (!options.isEphemeral() && channel.listen(options.profile)) {
        QObject::connect(&channel, &dmu::InstanceChannel::urlsReceived, &window,
                         &dmu::BrowserWindow::openExternalUrls);
    }
    window.show();
    return app.exec();
}
