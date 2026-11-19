#pragma once

#include "core/downloads.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <memory>
#include <optional>

class QFile;
class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;

namespace dmu {

// Розширений менеджер завантажень: паралельні частини (HTTP Range), пауза/відновлення,
// черга, загальний ліміт швидкості, автосортування за категоріями.
// Залежить лише від Qt Network (WebEngine не потрібен), порт android/.../DownloadEngine.kt.
class DownloadEngine final : public QObject
{
    Q_OBJECT

public:
    // Додаткові заголовки запиту (лише в пам'яті: після перезапуску докачування йде без них).
    struct RequestExtras {
        QByteArray cookie;
        QString referer;
        QString userAgent;
    };

    // rootDir — корінь завантажень; statePath — JSON зі списком (порожній шлях = без збереження).
    DownloadEngine(QNetworkAccessManager *network, const QString &rootDir, const QString &statePath, QObject *parent = nullptr);
    ~DownloadEngine() override;

    void setConfig(const dl::Config &config);
    dl::Config config() const { return config_; }

    // Завантажує список зі statePath; активні завдання стають призупиненими.
    void load();
    void save();

    // Повертає id або порожній рядок, якщо схема не http/https.
    QString add(const QUrl &url, const QString &suggestedName = {}, bool persist = true, const RequestExtras &extras = {});
    void pause(const QString &id);
    void resume(const QString &id);
    void cancel(const QString &id);
    // Видаляє запис; з deleteFile — і завантажений файл (або недокачану частину).
    bool remove(const QString &id, bool deleteFile);
    void clearFinished();

    QList<dl::Task> tasks() const { return store_.all(); }
    std::optional<dl::Task> task(const QString &id) const { return store_.get(id); }
    int activeCount() const;

signals:
    void changed();
    void finished(const QString &id, bool ok);
    void message(const QString &text);

private:
    struct Stream;
    struct Runtime {
        std::shared_ptr<QFile> file;  // shared_ptr: QHash вимагає копіювання значень
        QList<std::shared_ptr<Stream>> streams;
        RequestExtras extras;
        qint64 lastReceived{0};
        int restarts{0};
    };

    void schedule();
    void start(const QString &id);
    void probe(const QString &id);
    void onProbeMeta(const QString &id, const std::shared_ptr<Stream> &stream);
    void startSingle(const QString &id, const std::shared_ptr<Stream> &existing);
    void startParts(const QString &id);
    void startPart(const QString &id, int index);
    void onPartData(const QString &id, int index, const std::shared_ptr<Stream> &s, const QByteArray &data);
    void onPartDone(const QString &id, int index, const std::shared_ptr<Stream> &s);
    void onSingleData(const QString &id, const QByteArray &data);
    void onSingleDone(const QString &id, const std::shared_ptr<Stream> &s);
    void restartFromScratch(const QString &id, const QString &why);

    void complete(const QString &id);
    void fail(const QString &id, const QString &error);
    void stopStreams(const QString &id);
    void closeFile(const QString &id);

    bool openPartFile(const QString &id, bool truncate);
    QString chooseLocation(dl::Task &task) const;
    static QString partPath(const dl::Task &task) { return task.location + QStringLiteral(".dmupart"); }

    std::shared_ptr<Stream> makeStream(QNetworkReply *reply, const QString &id, int index);
    void pump(const std::shared_ptr<Stream> &s);
    QNetworkRequest buildRequest(const QString &id, const dl::Task &task) const;
    void tick();
    void markDirty() { dirty_ = true; }
    void update(const QString &id, const std::function<dl::Task(const dl::Task &)> &change);

    QNetworkAccessManager *network_;
    QString rootDir_;
    QString statePath_;
    dl::Config config_;
    dl::Store store_;
    dl::SpeedLimiter limiter_;
    QHash<QString, Runtime> runtime_;
    QTimer ticker_;
    bool dirty_{false};
};

} // namespace dmu
