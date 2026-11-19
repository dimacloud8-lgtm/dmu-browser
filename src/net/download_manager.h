#pragma once

#include <QList>
#include <QObject>
#include <functional>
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
    QString resourcesDirectory;  // "<name>_files" next to a page saved as complete HTML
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
    // Called first for every request; returning true means the request was handled elsewhere.
    void setInterceptor(std::function<bool(QWebEngineDownloadRequest *)> interceptor) { interceptor_ = std::move(interceptor); }

    const QList<DownloadRecord> &records() const { return records_; }
    int activeCount() const;

    void pause(int index);
    void resume(int index);
    void cancel(int index);
    void clearFinished();

    // Removes records from the list (running ones are cancelled first). With
    // `deleteFiles` the downloaded files (and saved-page resource folders) are
    // deleted from disk. Returns how many records were removed.
    int remove(const QList<int> &indexes, bool deleteFiles);
    // Adds an already finished download (used for tests and restored lists).
    void addCompleted(const QString &filePath, const QString &resourcesDirectory = {});

signals:
    void message(const QString &text);
    void changed();

private:
    std::function<bool(QWebEngineDownloadRequest *)> interceptor_;
    int indexOf(const QWebEngineDownloadRequest *request) const;
    void update(const QWebEngineDownloadRequest *request);

    QWidget *dialogParent_;
    Config config_;
    QList<DownloadRecord> records_;
};

} // namespace dmu
