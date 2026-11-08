#pragma once

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

class QWebEngineDownloadRequest;
class QWidget;

namespace dmu {

struct DownloadRecord {
    QString fileName;
    QString filePath;
    qint64 received{0};
    qint64 total{-1};
    bool paused{false};
    enum class State { Running, Completed, Cancelled, Failed } state{State::Running};
    QPointer<QWebEngineDownloadRequest> request;
};

class DownloadManager final : public QObject
{
    Q_OBJECT

public:
    struct Config {
        bool allowed{true};
        bool askLocation{false};
    };

    explicit DownloadManager(QWidget *dialogParent, QObject *parent = nullptr);

    void setConfig(const Config &config) { config_ = config; }
    void handleDownload(QWebEngineDownloadRequest *request);

    const QList<DownloadRecord> &records() const { return records_; }
    int activeCount() const;

    void pause(int index);
    void resume(int index);
    void cancel(int index);
    void clearFinished();

signals:
    void message(const QString &text);
    void changed();

private:
    int indexOf(const QWebEngineDownloadRequest *request) const;
    void update(const QWebEngineDownloadRequest *request);

    QWidget *dialogParent_;
    Config config_;
    QList<DownloadRecord> records_;
};

} // namespace dmu
