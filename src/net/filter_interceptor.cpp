#include "filter_interceptor.h"

#include "core/url_utils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QReadLocker>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextStream>
#include <QUrl>
#include <QWebEngineUrlRequestInfo>
#include <QWriteLocker>

namespace dmu {

namespace {
constexpr qsizetype MaximumListBytes = 2 * 1024 * 1024;
constexpr qsizetype MaximumHostCount = 50000;

// Reads and parses a host list; returns false when limits are exceeded.
bool readHostList(const QString &path, QSet<QString> &out, QString *error)
{
    QFile source(path);
    if (!source.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error) *error = source.errorString();
        return false;
    }
    if (source.size() > MaximumListBytes) {
        if (error) *error = QStringLiteral("Файл перевищує ліміт 2 МБ.");
        return false;
    }

    QTextStream stream(&source);
    while (!stream.atEnd()) {
        for (const QString &host : FilterInterceptor::parseHostLine(stream.readLine())) {
            out.insert(host);
            if (out.size() > MaximumHostCount) {
                if (error) *error = QStringLiteral("Перевищено ліміт 50 000 доменів.");
                return false;
            }
        }
    }
    return true;
}
} // namespace

QSet<QString> FilterInterceptor::defaultHosts()
{
    return {
        "doubleclick.net", "googlesyndication.com", "google-analytics.com",
        "googletagmanager.com", "adservice.google.com", "scorecardresearch.com",
        "connect.facebook.net", "facebook.net", "hotjar.com", "mixpanel.com",
        "segment.io", "taboola.com", "outbrain.com", "adnxs.com",
        "criteo.com", "quantserve.com", "amazon-adsystem.com",
    };
}

FilterInterceptor::FilterInterceptor(QString listPath, QSet<QString> policyHosts,
                                     QObject *parent)
    : QWebEngineUrlRequestInterceptor(parent),
      builtinHosts_(defaultHosts()),
      policyHosts_(std::move(policyHosts)),
      listPath_(std::move(listPath))
{
    QSet<QString> loaded;
    if (readHostList(listPath_, loaded, nullptr)) importedHosts_ = std::move(loaded);
}

bool FilterInterceptor::isValidHostname(const QString &hostname)
{
    if (hostname.isEmpty() || hostname.size() > 253
        || hostname.startsWith(QLatin1Char('.')) || hostname.endsWith(QLatin1Char('.'))) {
        return false;
    }
    static const QRegularExpression pattern(QStringLiteral(
        "^(?=.{1,253}$)(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\\.)+"
        "[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$"));
    return pattern.match(hostname).hasMatch();
}

QStringList FilterInterceptor::parseHostLine(const QString &line)
{
    const QString content = line.section(QLatin1Char('#'), 0, 0).trimmed();
    if (content.isEmpty()) return {};

    static const QRegularExpression whitespace(QStringLiteral("\\s+"));
    const QStringList tokens = content.split(whitespace, Qt::SkipEmptyParts);
    if (tokens.isEmpty()) return {};

    QHostAddress address;
    const int firstHost = (tokens.size() > 1 && address.setAddress(tokens.first())) ? 1 : 0;

    QStringList result;
    for (int i = firstHost; i < tokens.size(); ++i) {
        const QString host = url::normalizeHost(tokens.at(i));
        if (isValidHostname(host)) result.append(host);
    }
    return result;
}

void FilterInterceptor::setOptions(const InterceptorOptions &options,
                                   const QStringList &httpsExceptions)
{
    upgradeHttps_ = options.upgradeHttps;
    sendGpc_ = options.sendGpc;
    blockTrackers_ = options.blockTrackers;

    QSet<QString> exceptions;
    for (const QString &host : httpsExceptions) {
        if (const QString normalized = url::normalizeHost(host); !normalized.isEmpty()) {
            exceptions.insert(normalized);
        }
    }
    QWriteLocker guard(&lock_);
    httpsExceptions_ = std::move(exceptions);
}

void FilterInterceptor::interceptRequest(QWebEngineUrlRequestInfo &info)
{
    const QUrl requestUrl = info.requestUrl();
    const QString host = requestUrl.host(QUrl::EncodeUnicode).toLower();
    if (host.isEmpty()) return;

    bool httpsException = false;
    {
        QReadLocker guard(&lock_);
        const bool blocked = url::hostInSet(host, policyHosts_)
            || (blockTrackers_.load()
                && (url::hostInSet(host, builtinHosts_)
                    || url::hostInSet(host, importedHosts_)));
        if (blocked) {
            blockedRequests_.fetch_add(1, std::memory_order_relaxed);
            info.block(true);
            return;
        }
        httpsException = url::hostInSet(host, httpsExceptions_);
    }

    if (sendGpc_.load()) {
        info.setHttpHeader("Sec-GPC", "1");
        info.setHttpHeader("DNT", "1");
    }

    if (upgradeHttps_.load() && !httpsException
        && requestUrl.scheme() == QLatin1String("http")
        && info.requestMethod() == "GET" && !url::isLocalOrPrivateHost(host)) {
        QUrl upgraded = requestUrl;
        upgraded.setScheme(QStringLiteral("https"));
        if (upgraded.port() == 80) upgraded.setPort(-1);
        info.redirect(upgraded);
    }
}

bool FilterInterceptor::persist(const QSet<QString> &hosts, QString *errorMessage) const
{
    if (!QDir().mkpath(QFileInfo(listPath_).absolutePath())) {
        if (errorMessage) *errorMessage = QStringLiteral("Не вдалося створити каталог фільтрів.");
        return false;
    }
    QSaveFile output(listPath_);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (errorMessage) *errorMessage = output.errorString();
        return false;
    }

    QStringList sorted = hosts.values();
    sorted.sort();
    QTextStream writer(&output);
    writer << "# DMU host filter list; hostname or hosts-file format\n";
    for (const QString &host : sorted) writer << host << '\n';
    writer.flush();

    if (!output.commit()) {
        if (errorMessage) *errorMessage = output.errorString();
        return false;
    }
    return true;
}

bool FilterInterceptor::importList(const QString &sourcePath, ImportMode mode,
                                   QString *errorMessage)
{
    QSet<QString> imported;
    if (!readHostList(sourcePath, imported, errorMessage)) return false;
    if (imported.isEmpty()) {
        if (errorMessage) *errorMessage = QStringLiteral("У файлі не знайдено коректних доменів.");
        return false;
    }

    QSet<QString> result;
    if (mode == ImportMode::Merge) {
        QReadLocker guard(&lock_);
        result = importedHosts_;
    }
    result.unite(imported);
    if (result.size() > MaximumHostCount) {
        if (errorMessage) *errorMessage = QStringLiteral("Перевищено ліміт 50 000 доменів.");
        return false;
    }
    if (!persist(result, errorMessage)) return false;

    QWriteLocker guard(&lock_);
    importedHosts_ = std::move(result);
    return true;
}

int FilterInterceptor::blockedHostCount() const
{
    QReadLocker guard(&lock_);
    return static_cast<int>((builtinHosts_ | importedHosts_ | policyHosts_).size());
}

} // namespace dmu
