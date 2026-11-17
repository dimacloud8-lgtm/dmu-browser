#pragma once

#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>

namespace dmu {

// Starts a bundled tor binary (<app>/tor/tor[.exe]) listening on a loopback
// SOCKS endpoint. Nothing is started when no binary is shipped or when the
// endpoint points to another machine.
class TorManager final : public QObject
{
    Q_OBJECT

public:
    explicit TorManager(QObject *parent = nullptr);
    ~TorManager() override;

    static QString defaultExecutable();
    static bool canAutostart(const QString &endpoint, const QString &executable);
    static QByteArray buildTorrc(quint16 socksPort, const QString &dataDirectory,
                                 const QString &geoip4, const QString &geoip6);
    // "Bootstrapped 45% (...)" -> 45, anything else -> -1.
    static int parseBootstrapPercent(const QString &line);

    bool start(const QString &executable, const QString &endpoint, const QString &workDirectory);
    void stop();
    bool isRunning() const { return process_.state() != QProcess::NotRunning; }

signals:
    void progress(int percent);
    void ready();
    void failed(const QString &reason);

private:
    void onOutput();
    void fail(const QString &reason);

    QProcess process_;
    QTimer timeout_;
    QString tail_;
    bool ready_{false};
    bool finished_{false};
};

} // namespace dmu
