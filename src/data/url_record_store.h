#pragma once

#include "time_range.h"

#include <QDateTime>
#include <QList>
#include <QSet>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>

namespace dmu {

struct UrlRecord {
    QUrl url;
    QString title;
    QDateTime time;
};

// Newest-first list of visited/bookmarked URLs with atomic JSON persistence.
// An empty path keeps the store in memory only (private / Tor windows).
class UrlRecordStore final : public QObject
{
    Q_OBJECT

public:
    UrlRecordStore(QString path, qsizetype capacity, QObject *parent = nullptr);
    ~UrlRecordStore() override;

    const QList<UrlRecord> &records() const { return records_; }
    bool contains(const QUrl &url) const;
    QList<UrlRecord> search(const QString &text) const;

    // Inserts or moves to the front; keeps a previously known title when
    // the new one is empty.
    void upsert(const QUrl &url, const QString &title);
    void updateTitle(const QUrl &url, const QString &title);
    void remove(const QUrl &url);
    // Removes records whose time lies in `range`; returns how many were removed.
    qsizetype removeBetween(const TimeRange &range);
    qsizetype countBetween(const TimeRange &range) const;
    qsizetype removeUrls(const QList<QUrl> &urls);
    void clear();
    void flush();
    // Результат синхронізації: записи з `live` замінюють локальні за URL, адреси з `removed` видаляються,
    // локальні записи, що з'явилися під час синхронізації, зберігаються.
    void applySync(const QList<UrlRecord> &live, const QSet<QString> &removed);

signals:
    void changed();

private:
    void load();
    void scheduleSave();
    qsizetype indexOf(const QUrl &url) const;

    QString path_;
    qsizetype capacity_;
    QList<UrlRecord> records_;
    QTimer saveTimer_;
    bool dirty_{false};
};

} // namespace dmu
