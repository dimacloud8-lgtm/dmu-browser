#include "download_manager.h"

#include "core/file_utils.h"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QStandardPaths>
#include <QWebEngineDownloadRequest>
#include <algorithm>
#include <functional>

namespace dmu {

DownloadManager::DownloadManager(QWidget *dialogParent, QObject *parent)
    : QObject(parent), dialogParent_(dialogParent) {}

void DownloadManager::handleDownload(QWebEngineDownloadRequest *request)
{
    if (!request) return;
    if (interceptor_ && interceptor_(request)) return;
    if (!config_.allowed) {
        request->cancel();
        emit message(QStringLiteral("Завантаження заборонені політикою."));
        return;
    }

    const QString downloads = QStandardPaths::writableLocation(
        QStandardPaths::DownloadLocation);
    QDir().mkpath(downloads);

    QString directory = downloads;
    QString name = sanitizeFileName(request->downloadFileName());
    const bool isPage = request->isSavePageDownload();
    QString resourcesDirectory;

    if (isPage) {
        // "Save page": always ask where to put it and in which format.
        const QString complete = QStringLiteral("Вебсторінка повністю (*.html *.htm)");
        const QString single = QStringLiteral("Вебсторінка лише HTML (*.html *.htm)");
        const QString mhtml = QStringLiteral("Вебархів, один файл (*.mhtml)");
        QString selected = complete;
        const QString chosen = QFileDialog::getSaveFileName(
            dialogParent_, QStringLiteral("Зберегти сторінку як"),
            QDir(downloads).filePath(QFileInfo(name).completeBaseName() + QStringLiteral(".html")),
            complete + QStringLiteral(";;") + single + QStringLiteral(";;") + mhtml, &selected);
        if (chosen.isEmpty()) {
            request->cancel();
            return;
        }
        QString target = chosen;
        if (selected == mhtml) {
            request->setSavePageFormat(QWebEngineDownloadRequest::MimeHtmlSaveFormat);
            if (QFileInfo(target).suffix().isEmpty()) target += QStringLiteral(".mhtml");
        } else {
            request->setSavePageFormat(selected == complete
                ? QWebEngineDownloadRequest::CompleteHtmlSaveFormat
                : QWebEngineDownloadRequest::SingleHtmlSaveFormat);
            if (QFileInfo(target).suffix().isEmpty()) target += QStringLiteral(".html");
            if (selected == complete) {
                resourcesDirectory = QFileInfo(target).absolutePath() + QLatin1Char('/')
                    + QFileInfo(target).completeBaseName() + QStringLiteral("_files");
            }
        }
        const QFileInfo info(target);
        directory = info.absolutePath();
        name = sanitizeFileName(info.fileName());
    } else if (config_.askLocation) {
        const QString chosen = QFileDialog::getSaveFileName(
            dialogParent_, QStringLiteral("Зберегти файл"),
            QDir(downloads).filePath(name));
        if (chosen.isEmpty()) {
            request->cancel();
            return;
        }
        const QFileInfo info(chosen);
        directory = info.absolutePath();
        name = sanitizeFileName(info.fileName());
    }

    const QString path = (config_.askLocation || isPage)
        ? QDir(directory).filePath(name)  // user confirmed overwrite in dialog
        : uniqueFilePath(directory, name);
    const QString finalName = QFileInfo(path).fileName();

    if (isDangerousFileName(finalName)) {
        const auto answer = QMessageBox::warning(
            dialogParent_, QStringLiteral("Небезпечний тип файлу"),
            QStringLiteral("Файл «%1» може виконувати код на вашому комп'ютері.\n"
                           "Завантажувати лише з довірених джерел. Продовжити?")
                .arg(finalName),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Yes) {
            request->cancel();
            return;
        }
    }

    request->setDownloadDirectory(QFileInfo(path).absolutePath());
    request->setDownloadFileName(finalName);

    DownloadRecord record;
    record.fileName = finalName;
    record.filePath = path;
    record.request = request;
    record.resourcesDirectory = resourcesDirectory;
    records_.prepend(record);

    connect(request, &QWebEngineDownloadRequest::receivedBytesChanged, this,
            [this, request] { update(request); });
    connect(request, &QWebEngineDownloadRequest::totalBytesChanged, this,
            [this, request] { update(request); });
    connect(request, &QWebEngineDownloadRequest::isPausedChanged, this,
            [this, request] { update(request); });
    connect(request, &QWebEngineDownloadRequest::stateChanged, this,
            [this, request](QWebEngineDownloadRequest::DownloadState) { update(request); });

    request->accept();
    emit message(QStringLiteral("Завантаження: ") + finalName);
    emit changed();
}

int DownloadManager::indexOf(const QWebEngineDownloadRequest *request) const
{
    for (int i = 0; i < records_.size(); ++i) {
        if (records_.at(i).request == request) return i;
    }
    return -1;
}

void DownloadManager::update(const QWebEngineDownloadRequest *request)
{
    const int index = indexOf(request);
    if (index < 0) return;

    DownloadRecord &record = records_[index];
    record.received = request->receivedBytes();
    record.total = request->totalBytes();
    record.paused = request->isPaused();

    using State = DownloadRecord::State;
    switch (request->state()) {
    case QWebEngineDownloadRequest::DownloadCompleted:
        record.state = State::Completed;
        emit message(QStringLiteral("Завантажено: ") + record.fileName);
        break;
    case QWebEngineDownloadRequest::DownloadCancelled:
        record.state = State::Cancelled;
        break;
    case QWebEngineDownloadRequest::DownloadInterrupted:
        record.state = State::Failed;
        emit message(QStringLiteral("Помилка завантаження: ") + record.fileName);
        break;
    default:
        record.state = State::Running;
        break;
    }
    emit changed();
}

int DownloadManager::activeCount() const
{
    int count = 0;
    for (const DownloadRecord &record : records_) {
        if (record.state == DownloadRecord::State::Running) ++count;
    }
    return count;
}

void DownloadManager::pause(int index)
{
    if (index >= 0 && index < records_.size() && records_.at(index).request) {
        records_.at(index).request->pause();
    }
}

void DownloadManager::resume(int index)
{
    if (index >= 0 && index < records_.size() && records_.at(index).request) {
        records_.at(index).request->resume();
    }
}

void DownloadManager::cancel(int index)
{
    if (index >= 0 && index < records_.size() && records_.at(index).request) {
        records_.at(index).request->cancel();
    }
}

int DownloadManager::remove(const QList<int> &indexes, bool deleteFiles)
{
    QList<int> sorted = indexes;
    std::sort(sorted.begin(), sorted.end(), std::greater<int>());  // from the end: indexes stay valid
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());

    int removed = 0;
    for (const int index : sorted) {
        if (index < 0 || index >= records_.size()) continue;
        const DownloadRecord record = records_.at(index);
        if (record.state == DownloadRecord::State::Running && record.request) record.request->cancel();
        records_.removeAt(index);
        ++removed;
        if (!deleteFiles) continue;

        const QFileInfo file(record.filePath);
        if (file.isFile() && !file.isSymLink()) QFile::remove(record.filePath);
        const QFileInfo resources(record.resourcesDirectory);
        if (!record.resourcesDirectory.isEmpty() && resources.isDir() && !resources.isSymLink()) {
            QDir(record.resourcesDirectory).removeRecursively();
        }
    }
    if (removed > 0) emit changed();
    return removed;
}

void DownloadManager::addCompleted(const QString &filePath, const QString &resourcesDirectory)
{
    DownloadRecord record;
    record.fileName = QFileInfo(filePath).fileName();
    record.filePath = filePath;
    record.resourcesDirectory = resourcesDirectory;
    record.state = DownloadRecord::State::Completed;
    record.received = record.total = QFileInfo(filePath).size();
    records_.prepend(record);
    emit changed();
}

void DownloadManager::clearFinished()
{
    records_.removeIf([](const DownloadRecord &record) {
        return record.state != DownloadRecord::State::Running;
    });
    emit changed();
}

} // namespace dmu
