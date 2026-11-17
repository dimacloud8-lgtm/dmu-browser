#include "tor_manager.h"

#include "core/launch_options.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace dmu {

namespace {
constexpr int BootstrapTimeoutMs = 150 * 1000;
constexpr int StopWaitMs = 3000;
constexpr int TailLimit = 600;

QString quoted(const QString &path)
{
    QString value = QDir::fromNativeSeparators(path);
    value.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QLatin1Char('"') + value + QLatin1Char('"');
}
} // namespace

TorManager::TorManager(QObject *parent) : QObject(parent)
{
    process_.setProcessChannelMode(QProcess::MergedChannels);
#ifdef Q_OS_WIN
    process_.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#endif
    timeout_.setSingleShot(true);
    timeout_.setInterval(BootstrapTimeoutMs);

    connect(&process_, &QProcess::readyRead, this, &TorManager::onOutput);
    connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) fail(QStringLiteral("не вдалося запустити tor"));
    });
    connect(&process_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        if (!ready_) fail(QStringLiteral("tor завершився (код %1)\n%2").arg(code).arg(tail_));
    });
    connect(&timeout_, &QTimer::timeout, this, [this] {
        if (!ready_) fail(QStringLiteral("tor не підключився за 150 секунд"));
    });
}

TorManager::~TorManager() { stop(); }

QString TorManager::defaultExecutable()
{
#ifdef Q_OS_WIN
    const QString name = QStringLiteral("tor/tor.exe");
#else
    const QString name = QStringLiteral("tor/tor");
#endif
    const QString path = QCoreApplication::applicationDirPath() + QLatin1Char('/') + name;
    return QFileInfo::exists(path) ? path : QString();
}

bool TorManager::canAutostart(const QString &endpoint, const QString &executable)
{
    QString host;
    quint16 port = 0;
    return !executable.isEmpty() && QFileInfo::exists(executable)
        && splitSocksEndpoint(endpoint, &host, &port) && isLoopbackHost(host) && port > 0;
}

QByteArray TorManager::buildTorrc(quint16 socksPort, const QString &dataDirectory,
                                  const QString &geoip4, const QString &geoip6)
{
    QStringList lines{
        QStringLiteral("SocksPort 127.0.0.1:%1 IsolateDestAddr").arg(socksPort),
        QStringLiteral("SafeSocks 1"),
        QStringLiteral("ClientOnly 1"),
        QStringLiteral("AvoidDiskWrites 1"),
        QStringLiteral("DataDirectory ") + quoted(dataDirectory),
        QStringLiteral("Log notice stdout"),
    };
    if (!geoip4.isEmpty()) lines << QStringLiteral("GeoIPFile ") + quoted(geoip4);
    if (!geoip6.isEmpty()) lines << QStringLiteral("GeoIPv6File ") + quoted(geoip6);
    return lines.join(QLatin1Char('\n')).toUtf8() + '\n';
}

int TorManager::parseBootstrapPercent(const QString &line)
{
    static const QRegularExpression pattern(QStringLiteral("Bootstrapped (\\d{1,3})%"));
    const auto match = pattern.match(line);
    return match.hasMatch() ? qBound(0, match.captured(1).toInt(), 100) : -1;
}

bool TorManager::start(const QString &executable, const QString &endpoint,
                       const QString &workDirectory)
{
    if (isRunning() || !canAutostart(endpoint, executable)) return false;

    QString host;
    quint16 port = 0;
    splitSocksEndpoint(endpoint, &host, &port);

    const QString dataDirectory = workDirectory + QStringLiteral("/data");
    if (!QDir().mkpath(dataDirectory)) return false;

    const QString torDirectory = QFileInfo(executable).absolutePath();
    const auto existing = [&](const QString &name) {
        const QString path = torDirectory + QStringLiteral("/data/") + name;
        return QFileInfo::exists(path) ? path : QString();
    };

    QSaveFile torrc(workDirectory + QStringLiteral("/torrc"));
    if (!torrc.open(QIODevice::WriteOnly)) return false;
    torrc.write(buildTorrc(port, dataDirectory, existing(QStringLiteral("geoip")),
                           existing(QStringLiteral("geoip6"))));
    if (!torrc.commit()) return false;

    tail_.clear();
    ready_ = false;
    finished_ = false;
    process_.setWorkingDirectory(torDirectory);
    process_.start(executable, {QStringLiteral("-f"), torrc.fileName()});
    timeout_.start();
    return true;
}

void TorManager::stop()
{
    timeout_.stop();
    if (process_.state() == QProcess::NotRunning) return;
    process_.disconnect(this);
    process_.terminate();
    if (!process_.waitForFinished(StopWaitMs)) {
        process_.kill();
        process_.waitForFinished(StopWaitMs);
    }
}

void TorManager::onOutput()
{
    const QString text = QString::fromUtf8(process_.readAll());
    tail_ = (tail_ + text).right(TailLimit);

    for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const int percent = parseBootstrapPercent(line);
        if (percent < 0 || ready_) continue;
        emit progress(percent);
        if (percent >= 100) {
            ready_ = true;
            timeout_.stop();
            emit ready();
        }
    }
}

void TorManager::fail(const QString &reason)
{
    if (finished_) return;
    finished_ = true;
    timeout_.stop();
    emit failed(reason);
}

} // namespace dmu
