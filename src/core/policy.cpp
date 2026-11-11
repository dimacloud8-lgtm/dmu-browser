#include "policy.h"

#include "url_utils.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace dmu {

namespace {
constexpr qint64 MaximumPolicyBytes = 1024 * 1024;

struct ParseContext {
    const QJsonObject &root;
    QString *error;

    bool fail(const QString &message) const
    {
        if (error) *error = message;
        return false;
    }

    bool readBool(const char *key, bool &out) const
    {
        const QJsonValue value = root.value(QLatin1String(key));
        if (value.isUndefined()) return true;
        if (!value.isBool()) return fail(QStringLiteral("«%1» має бути boolean").arg(key));
        out = value.toBool();
        return true;
    }

    bool readOptionalBool(const char *key, std::optional<bool> &out) const
    {
        const QJsonValue value = root.value(QLatin1String(key));
        if (value.isUndefined()) return true;
        if (!value.isBool()) return fail(QStringLiteral("«%1» має бути boolean").arg(key));
        out = value.toBool();
        return true;
    }

    bool readDomains(const char *key, QSet<QString> &out) const
    {
        const QJsonValue value = root.value(QLatin1String(key));
        if (value.isUndefined()) return true;
        if (!value.isArray()) return fail(QStringLiteral("«%1» має бути масивом").arg(key));
        for (const QJsonValue &item : value.toArray()) {
            const QString host = url::normalizeHost(item.toString());
            if (host.isEmpty()) {
                return fail(QStringLiteral("«%1» містить некоректний домен").arg(key));
            }
            out.insert(host);
        }
        return true;
    }
};
} // namespace

QString defaultPolicyPath()
{
#ifdef Q_OS_WIN
    return qEnvironmentVariable("ProgramData", QStringLiteral("C:/ProgramData"))
        + QStringLiteral("/DMU/policy.json");
#else
    return QStringLiteral("/etc/dmu/policy.json");
#endif
}

std::optional<Policy> parsePolicy(const QByteArray &json, QString *error)
{
    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) *error = QStringLiteral("Некоректний JSON: ") + parseError.errorString();
        return std::nullopt;
    }

    const QJsonObject root = document.object();
    const ParseContext ctx{root, error};
    Policy policy;

    if (const auto homepage = root.value(QLatin1String("homepage")); !homepage.isUndefined()) {
        const QUrl value(homepage.toString(), QUrl::StrictMode);
        const QString scheme = value.scheme();
        if (!value.isValid() || value.host().isEmpty()
            || (scheme != QLatin1String("http") && scheme != QLatin1String("https"))) {
            ctx.fail(QStringLiteral("«homepage» має бути http(s) URL"));
            return std::nullopt;
        }
        policy.homepage = value.toString();
    }
    if (const auto engine = root.value(QLatin1String("searchEngine")); !engine.isUndefined()) {
        if (!url::isValidSearchTemplate(engine.toString())) {
            ctx.fail(QStringLiteral("«searchEngine» має бути https URL з {query}"));
            return std::nullopt;
        }
        policy.searchEngine = engine.toString();
    }

    const bool ok = ctx.readOptionalBool("httpsOnly", policy.httpsOnly)
        && ctx.readOptionalBool("clearDataOnExit", policy.clearDataOnExit)
        && ctx.readBool("allowTor", policy.allowTor)
        && ctx.readBool("allowPrivateWindow", policy.allowPrivateWindow)
        && ctx.readBool("allowDevTools", policy.allowDevTools)
        && ctx.readBool("allowPasswordVault", policy.allowPasswordVault)
        && ctx.readBool("allowDownloads", policy.allowDownloads)
        && ctx.readBool("allowExtensions", policy.allowExtensions)
        && ctx.readBool("allowFilterImport", policy.allowFilterImport)
        && ctx.readBool("allowHistory", policy.allowHistory)
        && ctx.readDomains("blockedDomains", policy.blockedDomains)
        && ctx.readDomains("allowOnlyDomains", policy.allowOnlyDomains);
    if (!ok) return std::nullopt;
    return policy;
}

PolicyLoadResult loadPolicy(const QString &path)
{
    PolicyLoadResult result;
    QFile file(path);
    if (!file.exists()) return result;

    result.fileFound = true;
    if (!file.open(QIODevice::ReadOnly) || file.size() > MaximumPolicyBytes) {
        result.error = QStringLiteral("Файл політики недоступний або завеликий.");
        return result;
    }
    if (const auto parsed = parsePolicy(file.readAll(), &result.error)) {
        result.policy = *parsed;
    }
    return result;
}

bool isNavigationAllowed(const Policy &policy, const QUrl &url)
{
    const QString scheme = url.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) {
        return true;  // scheme rules are enforced elsewhere
    }
    const QString host = url::normalizeHost(url.host());
    if (url::hostInSet(host, policy.blockedDomains)) return false;
    return policy.allowOnlyDomains.isEmpty()
        || url::hostInSet(host, policy.allowOnlyDomains);
}

} // namespace dmu
