#pragma once

#include <QList>
#include <QObject>
#include <QStringList>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace dmu {

// Translates a list of page texts through Google's public translate endpoint.
// Texts go out in batches (one text per line); a batch whose answer does not
// have the same number of lines is split in halves until it matches.
class TextTranslator final : public QObject
{
    Q_OBJECT

public:
    // `endpointOverride` is only for tests (a local mock server).
    TextTranslator(QNetworkAccessManager *network, QObject *parent = nullptr,
                   const QUrl &endpointOverride = {});

    void start(const QStringList &texts, const QString &targetLanguage);
    void abort();

    static constexpr int MaximumParallelRequests = 3;
    static constexpr int MaximumRequests = 150;

signals:
    void finished(const QStringList &translated, const QString &sourceLanguage);
    void failed(const QString &reason);

private:
    void pump();
    void startRequest(const QList<int> &indexes);
    void onReply(QNetworkReply *reply, const QList<int> &indexes);
    void fail(const QString &reason);

    QNetworkAccessManager *network_;
    QUrl endpoint_;
    QStringList texts_;
    QStringList result_;
    QList<QList<int>> queue_;
    QList<QNetworkReply *> active_;
    QString sourceLanguage_;
    int requests_{0};
    int pendingRetries_{0};
    bool done_{true};
};

} // namespace dmu
