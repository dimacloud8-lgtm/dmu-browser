#include "settings.h"
#include "video.h"

#include "assistant.h"
#include "translate.h"
#include "url_utils.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>

#include <algorithm>

namespace dmu {

const QStringList &builtInBackgroundIds()
{
    static const QStringList ids{
        QStringLiteral("neon_shield"), QStringLiteral("app_icon"), QStringLiteral("cyber_grid"),
        QStringLiteral("aurora"), QStringLiteral("circuit"), QStringLiteral("dawn")};
    return ids;
}

const QStringList &animatedBackgroundIds()
{
    static const QStringList ids{
        QStringLiteral("anim_aurora"), QStringLiteral("anim_stars"),
        QStringLiteral("anim_grid"), QStringLiteral("anim_waves")};
    return ids;
}

const QStringList &backgroundFitModes()
{
    static const QStringList modes{QStringLiteral("cover"), QStringLiteral("contain"), QStringLiteral("stretch"),
                                   QStringLiteral("center")};
    return modes;
}

bool isValidStartBackground(const QString &id)
{
    return id == QLatin1String("none") || id == QLatin1String("custom")
        || builtInBackgroundIds().contains(id) || animatedBackgroundIds().contains(id);
}

namespace {
QStringList sanitizedHosts(const QStringList &values)
{
    QStringList result;
    for (const QString &value : values) {
        const QString host = url::normalizeHost(value);
        if (!host.isEmpty() && !result.contains(host)) result.append(host);
    }
    return result;
}
} // namespace

Settings loadSettings(const QString &path)
{
    Settings defaults;
    QSettings store(path, QSettings::IniFormat);

    Settings s;
    s.homepage = store.value("homepage", defaults.homepage).toString();
    s.searchEngine = store.value("searchEngine", defaults.searchEngine).toString();
    s.httpsOnly = store.value("httpsOnly", defaults.httpsOnly).toBool();
    s.httpsExceptions = sanitizedHosts(
        store.value("httpsExceptions").toStringList());
    s.sendGpc = store.value("sendGpc", defaults.sendGpc).toBool();
    s.blockTrackers = store.value("blockTrackers", defaults.blockTrackers).toBool();
    s.blockThirdPartyCookies = store.value(
        "blockThirdPartyCookies", defaults.blockThirdPartyCookies).toBool();
    s.restoreSession = store.value("restoreSession", defaults.restoreSession).toBool();
    s.askDownloadLocation = store.value(
        "askDownloadLocation", defaults.askDownloadLocation).toBool();
    s.advancedDownloads = store.value("advancedDownloads", defaults.advancedDownloads).toBool();
    s.downloadParts = qBound(1, store.value("downloadParts", defaults.downloadParts).toInt(), 8);
    s.downloadConcurrent = qBound(1, store.value("downloadConcurrent", defaults.downloadConcurrent).toInt(), 5);
    s.downloadLimitKbps = qBound(0, store.value("downloadLimitKbps", defaults.downloadLimitKbps).toInt(), 100000);
    s.downloadAutoSort = store.value("downloadAutoSort", defaults.downloadAutoSort).toBool();
    s.speechRate = qBound(50, store.value("speechRate", defaults.speechRate).toInt(), 300);
    s.speechPitch = qBound(50, store.value("speechPitch", defaults.speechPitch).toInt(), 200);
    s.speechVoice = store.value("speechVoice", defaults.speechVoice).toString().left(200);
    s.videoRate = qBound(50, store.value("videoRate", defaults.videoRate).toInt(), 300);
    s.videoAutoFullscreen = store.value("videoAutoFullscreen", defaults.videoAutoFullscreen).toBool();
    s.videoGestures = store.value("videoGestures", defaults.videoGestures).toBool();
    s.mouseGestures = store.value("mouseGestures", defaults.mouseGestures).toBool();
    s.tabArchiveDays = store.value("tabArchiveDays", defaults.tabArchiveDays).toInt();
    s.subtitleAuto = store.value("subtitleAuto", defaults.subtitleAuto).toBool();
    s.subtitleLang = store.value("subtitleLang", defaults.subtitleLang).toString().toLower();
    s.subtitleSize = store.value("subtitleSize", defaults.subtitleSize).toInt();
    s.subtitleColor = store.value("subtitleColor", defaults.subtitleColor).toString();
    s.subtitleBackground = store.value("subtitleBackground", defaults.subtitleBackground).toInt();
    s.aiModel = dmu::ai::models::normalize(store.value("aiModel", defaults.aiModel).toString());
    s.aiConsent = store.value("aiConsent", defaults.aiConsent).toBool();
    s.clearDataOnExit = store.value("clearDataOnExit", defaults.clearDataOnExit).toBool();
    s.webglEnabled = store.value("webglEnabled", defaults.webglEnabled).toBool();
    s.fingerprintProtection = store.value("fingerprintProtection", defaults.fingerprintProtection).toBool();
    s.approximateLocation = store.value("approximateLocation", defaults.approximateLocation).toBool();
    s.permissionAutoRevokeDays = std::clamp(
        store.value("permissionAutoRevokeDays", defaults.permissionAutoRevokeDays).toInt(), 0, 365);
    s.translateTarget = store.value("translateTarget", defaults.translateTarget).toString();
    s.translateOffer = store.value("translateOffer", defaults.translateOffer).toBool();
    s.extensionsEnabled = store.value("extensionsEnabled", defaults.extensionsEnabled).toBool();
    s.sleepingTabs = store.value("sleepingTabs", defaults.sleepingTabs).toBool();
    s.sleepAfterMinutes = store.value("sleepAfterMinutes", defaults.sleepAfterMinutes).toInt();
    s.themeMode = store.value("themeMode", defaults.themeMode).toString();
    s.accentColor = store.value("accentColor", defaults.accentColor).toString();
    s.backgroundImage = store.value("backgroundImage", defaults.backgroundImage).toString();
    s.accentFromImage = store.value("accentFromImage", defaults.accentFromImage).toBool();
    s.startBackground = store.value("startBackground").toString();
    s.backgroundDim = store.value("backgroundDim", defaults.backgroundDim).toInt();
    s.backgroundFit = store.value("backgroundFit", defaults.backgroundFit).toString();
    s.backgroundZoom = store.value("backgroundZoom", defaults.backgroundZoom).toInt();
    s.backgroundPosX = store.value("backgroundPosX", defaults.backgroundPosX).toInt();
    s.backgroundPosY = store.value("backgroundPosY", defaults.backgroundPosY).toInt();
    s.backgroundBlur = store.value("backgroundBlur", defaults.backgroundBlur).toInt();

    if (!s.homepage.isEmpty() && url::fromUserInput(s.homepage, {}).isEmpty()) {
        s.homepage.clear();
    }
    s.sleepAfterMinutes = qBound(1, s.sleepAfterMinutes, 240);
    if (s.themeMode != QLatin1String("light") && s.themeMode != QLatin1String("dark")) {
        s.themeMode = defaults.themeMode;
    }
    static const QRegularExpression hexColor(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    if (!hexColor.match(s.accentColor).hasMatch()) s.accentColor = defaults.accentColor;
    if (!s.backgroundImage.isEmpty() && !QFileInfo::exists(s.backgroundImage)) s.backgroundImage.clear();
    // Files written before built-in backgrounds existed: a stored image means "custom".
    if (!store.contains("startBackground")) {
        s.startBackground = s.backgroundImage.isEmpty() ? defaults.startBackground : QStringLiteral("custom");
        if (s.backgroundImage.isEmpty()) s.accentFromImage = false;  // the old image is gone
    }
    if (!isValidStartBackground(s.startBackground)) s.startBackground = defaults.startBackground;
    if (s.startBackground == QLatin1String("custom") && s.backgroundImage.isEmpty()) {
        s.startBackground = QStringLiteral("none");
    }
    s.backgroundDim = qBound(0, s.backgroundDim, 80);
    if (!backgroundFitModes().contains(s.backgroundFit)) s.backgroundFit = defaults.backgroundFit;
    s.tabArchiveDays = qBound(0, s.tabArchiveDays, 365);
    s.subtitleSize = qBound(50, s.subtitleSize, 300);
    s.subtitleBackground = qBound(0, s.subtitleBackground, 100);
    if (!video::subtitleColorNames().contains(s.subtitleColor)) s.subtitleColor = defaults.subtitleColor;
    if (!video::isValidSubtitleLang(s.subtitleLang)) s.subtitleLang = defaults.subtitleLang;
    s.backgroundZoom = qBound(100, s.backgroundZoom, 300);
    s.backgroundPosX = qBound(0, s.backgroundPosX, 100);
    s.backgroundPosY = qBound(0, s.backgroundPosY, 100);
    s.backgroundBlur = qBound(0, s.backgroundBlur, 20);
    if (s.startBackground == QLatin1String("none") || (s.startBackground == QLatin1String("custom") && s.backgroundImage.isEmpty())) {
        s.accentFromImage = false;
    }
    if (!translate::isSupportedLanguage(s.translateTarget)) s.translateTarget = defaults.translateTarget;
    if (!url::isValidSearchTemplate(s.searchEngine)) {
        s.searchEngine = defaults.searchEngine;
    }
    return s;
}

bool saveSettings(const QString &path, const Settings &s)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSettings store(path, QSettings::IniFormat);
    store.setValue("homepage", s.homepage);
    store.setValue("searchEngine", s.searchEngine);
    store.setValue("httpsOnly", s.httpsOnly);
    store.setValue("httpsExceptions", sanitizedHosts(s.httpsExceptions));
    store.setValue("sendGpc", s.sendGpc);
    store.setValue("blockTrackers", s.blockTrackers);
    store.setValue("blockThirdPartyCookies", s.blockThirdPartyCookies);
    store.setValue("restoreSession", s.restoreSession);
    store.setValue("askDownloadLocation", s.askDownloadLocation);
    store.setValue("advancedDownloads", s.advancedDownloads);
    store.setValue("downloadParts", qBound(1, s.downloadParts, 8));
    store.setValue("downloadConcurrent", qBound(1, s.downloadConcurrent, 5));
    store.setValue("downloadLimitKbps", qBound(0, s.downloadLimitKbps, 100000));
    store.setValue("downloadAutoSort", s.downloadAutoSort);
    store.setValue("speechRate", qBound(50, s.speechRate, 300));
    store.setValue("speechPitch", qBound(50, s.speechPitch, 200));
    store.setValue("speechVoice", s.speechVoice.left(200));
    store.setValue("videoRate", qBound(50, s.videoRate, 300));
    store.setValue("videoAutoFullscreen", s.videoAutoFullscreen);
    store.setValue("videoGestures", s.videoGestures);
    store.setValue("mouseGestures", s.mouseGestures);
    store.setValue("tabArchiveDays", s.tabArchiveDays);
    store.setValue("subtitleAuto", s.subtitleAuto);
    store.setValue("subtitleLang", s.subtitleLang);
    store.setValue("subtitleSize", s.subtitleSize);
    store.setValue("subtitleColor", s.subtitleColor);
    store.setValue("subtitleBackground", s.subtitleBackground);
    store.setValue("aiModel", dmu::ai::models::normalize(s.aiModel));
    store.setValue("aiConsent", s.aiConsent);
    store.setValue("clearDataOnExit", s.clearDataOnExit);
    store.setValue("translateTarget", s.translateTarget);
    store.setValue("translateOffer", s.translateOffer);
    store.setValue("extensionsEnabled", s.extensionsEnabled);
    store.setValue("sleepingTabs", s.sleepingTabs);
    store.setValue("sleepAfterMinutes", s.sleepAfterMinutes);
    store.setValue("themeMode", s.themeMode);
    store.setValue("accentColor", s.accentColor);
    store.setValue("backgroundImage", s.backgroundImage);
    store.setValue("accentFromImage", s.accentFromImage);
    store.setValue("startBackground", s.startBackground);
    store.setValue("backgroundDim", s.backgroundDim);
    store.setValue("backgroundFit", s.backgroundFit);
    store.setValue("backgroundZoom", s.backgroundZoom);
    store.setValue("backgroundPosX", s.backgroundPosX);
    store.setValue("backgroundPosY", s.backgroundPosY);
    store.setValue("backgroundBlur", s.backgroundBlur);
    store.setValue("webglEnabled", s.webglEnabled);
    store.setValue("fingerprintProtection", s.fingerprintProtection);
    store.setValue("approximateLocation", s.approximateLocation);
    store.setValue("permissionAutoRevokeDays", s.permissionAutoRevokeDays);
    store.sync();
    return store.status() == QSettings::NoError;
}

Settings applyPolicy(Settings settings, const Policy &policy)
{
    if (policy.homepage) settings.homepage = *policy.homepage;
    if (policy.searchEngine) settings.searchEngine = *policy.searchEngine;
    if (policy.httpsOnly) {
        settings.httpsOnly = *policy.httpsOnly;
        if (settings.httpsOnly) settings.httpsExceptions.clear();
    }
    if (policy.clearDataOnExit) settings.clearDataOnExit = *policy.clearDataOnExit;
    return settings;
}

Settings withoutPolicyFields(Settings edited, const Settings &user,
                             const Policy &policy)
{
    if (policy.homepage) edited.homepage = user.homepage;
    if (policy.searchEngine) edited.searchEngine = user.searchEngine;
    if (policy.httpsOnly) {
        edited.httpsOnly = user.httpsOnly;
        edited.httpsExceptions = user.httpsExceptions;
    }
    if (policy.clearDataOnExit) edited.clearDataOnExit = user.clearDataOnExit;
    return edited;
}

} // namespace dmu
