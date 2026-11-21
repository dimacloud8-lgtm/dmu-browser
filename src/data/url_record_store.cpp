#include "url_record_store.h"

#include <algorithm>

#include <QSet>

#include "core/json_io.h"

#include <QJsonArray>
#include <QJsonObject>

namespace dmu {

namespace {
constexpr int SaveDelayMs = 1500;
}

UrlRecordStore::UrlRecordStore(QString path, qsizetype capacity, QObject *parent)
    : QObject(parent), path_(std::move(path)), capacity_(capacity)
{
    saveTimer_.setSingleShot(true);
    saveTimer_.setInterval(SaveDelayMs);
    connect(&saveTimer_, &QTimer::timeout, this, &UrlRecordStore::flush);
    load();
}

UrlRecordStore::~UrlRecordStore() { flush(); }

void UrlRecordStore::load()
{
    if (path_.isEmpty()) return;
    const auto document = readJsonFile(path_);
    if (!document || !document->isArray()) return;

    for (const QJsonValue &value : document->array()) {
        const QJsonObject object = value.toObject();
        const QUrl url(object.value("url").toString(), QUrl::StrictMode);
        if (!url.isValid() || url.isEmpty()) continue;
        records_.append({url, object.value("title").toString(),
                         QDateTime::fromString(object.value("time").toString(),
                                               Qt::ISODate)});
        if (records_.size() >= capacity_) break;
    }
}

qsizetype UrlRecordStore::indexOf(const QUrl &url) const
{
    for (qsizetype i = 0; i < records_.size(); ++i) {
        if (records_.at(i).url == url) return i;
    }
    return -1;
}

bool UrlRecordStore::contains(const QUrl &url) const { return indexOf(url) >= 0; }

QList<UrlRecord> UrlRecordStore::search(const QString &text) const
{
    const QString needle = text.trimmed();
    if (needle.isEmpty()) return records_;

    QList<UrlRecord> result;
    for (const UrlRecord &record : records_) {
        if (record.title.contains(needle, Qt::CaseInsensitive)
            || record.url.toString().contains(needle, Qt::CaseInsensitive)) {
            result.append(record);
        }
    }
    return result;
}

void UrlRecordStore::upsert(const QUrl &url, const QString &title)
{
    if (!url.isValid() || url.isEmpty()) return;

    QString effectiveTitle = title;
    if (const qsizetype existing = indexOf(url); existing >= 0) {
        if (effectiveTitle.isEmpty()) effectiveTitle = records_.at(existing).title;
        records_.removeAt(existing);
    }
    records_.prepend({url, effectiveTitle, QDateTime::currentDateTime()});
    while (records_.size() > capacity_) records_.removeLast();
    scheduleSave();
    emit changed();
}

void UrlRecordStore::updateTitle(const QUrl &url, const QString &title)
{
    const qsizetype index = indexOf(url);
    if (index < 0 || title.isEmpty() || records_.at(index).title == title) return;
    records_[index].title = title;
    scheduleSave();
    emit changed();
}

void UrlRecordStore::remove(const QUrl &url)
{
    const qsizetype index = indexOf(url);
    if (index < 0) return;
    records_.removeAt(index);
    scheduleSave();
    emit changed();
}

qsizetype UrlRecordStore::countBetween(const TimeRange &range) const
{
    qsizetype count = 0;
    for (const UrlRecord &record : records_) count += range.contains(record.time) ? 1 : 0;
    return count;
}

qsizetype UrlRecordStore::removeBetween(const TimeRange &range)
{
    const qsizetype removed = records_.removeIf(
        [&range](const UrlRecord &record) { return range.contains(record.time); });
    if (removed > 0) {
        scheduleSave();
        emit changed();
    }
    return removed;
}

qsizetype UrlRecordStore::removeUrls(const QList<QUrl> &urls)
{
    const QSet<QUrl> targets(urls.begin(), urls.end());
    const qsizetype removed = records_.removeIf(
        [&targets](const UrlRecord &record) { return targets.contains(record.url); });
    if (removed > 0) {
        scheduleSave();
        emit changed();
    }
    return removed;
}

void UrlRecordStore::clear()
{
    if (records_.isEmpty()) return;
    records_.clear();
    scheduleSave();
    emit changed();
}

void UrlRecordStore::applySync(const QList<UrlRecord> &live, const QSet<QString> &removed)
{
    QSet<QString> liveUrls;
    for (const UrlRecord &r : live) liveUrls.insert(r.url.toString(QUrl::FullyEncoded));
    QList<UrlRecord> merged = live;
    for (const UrlRecord &r : std::as_const(records_)) {
        const QString key = r.url.toString(QUrl::FullyEncoded);
        if (!liveUrls.contains(key) && !removed.contains(key)) merged.append(r);
    }
    std::stable_sort(merged.begin(), merged.end(), [](const UrlRecord &a, const UrlRecord &b) { return a.time > b.time; });
    while (merged.size() > capacity_) merged.removeLast();
    records_ = merged;
    scheduleSave();
    emit changed();
}

void UrlRecordStore::scheduleSave()
{
    if (path_.isEmpty()) return;
    dirty_ = true;
    saveTimer_.start();
}

void UrlRecordStore::flush()
{
    if (path_.isEmpty() || !dirty_) return;
    QJsonArray array;
    for (const UrlRecord &record : records_) {
        array.append(QJsonObject{
            {"url", record.url.toString(QUrl::FullyEncoded)},
            {"title", record.title},
            {"time", record.time.toString(Qt::ISODate)}});
    }
    dirty_ = !writeJsonAtomic(path_, QJsonDocument(array));
}

} // namespace dmu
