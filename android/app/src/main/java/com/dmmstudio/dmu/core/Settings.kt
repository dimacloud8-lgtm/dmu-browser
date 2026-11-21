package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asBool
import com.dmmstudio.dmu.core.Json.asInt
import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asObject
import com.dmmstudio.dmu.core.Json.asString

data class Settings(
    val homepage: String = "",                       // empty => built-in start page
    val searchEngine: String = UrlUtils.DEFAULT_SEARCH_TEMPLATE,
    val httpsOnly: Boolean = true,
    val httpsExceptions: List<String> = emptyList(), // hosts that may stay on plain HTTP
    val sendGpc: Boolean = true,                     // Sec-GPC + DNT
    val blockTrackers: Boolean = true,
    val blockThirdPartyCookies: Boolean = true,
    val restoreSession: Boolean = true,
    val clearDataOnExit: Boolean = false,
    val translateTarget: String = "uk",
    val translateOffer: Boolean = true,
    val safeBrowsing: Boolean = true,
    val sleepingTabs: Boolean = true,
    val sleepAfterMinutes: Int = 10,                 // 1..240
    val themeMode: String = "system",                // system | light | dark
    val accentColor: String = "#2f6df6",
    val textZoom: Int = 100,                         // 50..200
    val torSocks: String = "127.0.0.1:9050",         // SOCKS5 endpoint (Orbot / Tor) for Tor tabs
    val startBackground: String = "neon_shield",     // see Backgrounds.ids; "custom" => user image
    val backgroundDim: Int = 25,                     // 0..80, % of dark overlay on the background
    val backgroundImage: String = "",                // вибране власне зображення з бібліотеки (ім'я файлу bg_*.ext)
    val backgroundFit: String = "cover",             // cover | contain | stretch | center (лише власне зображення)
    val backgroundZoom: Int = 100,                   // 100..300 %
    val backgroundPosX: Int = 50,                    // 0..100 %, фокус по горизонталі
    val backgroundPosY: Int = 50,                    // 0..100 %, фокус по вертикалі
    val backgroundBlur: Int = 0,                     // 0..20 dp (Android 12+)
    val forceZoom: Boolean = true,                   // allow pinch zoom even where the page forbids it
    val offerSavePasswords: Boolean = true,
    val profiles: List<String> = emptyList(),        // extra isolated profiles (names validated by ProfileNames)
    val fingerprintProtection: Boolean = true,       // farble canvas/audio/WebGL/hardware fingerprints
    val approximateLocation: Boolean = false,        // coarsen geolocation given to sites
    val permissionAutoRevokeDays: Int = 30,          // 0 = never; idle "allow" rules are revoked after N days
    val downloadParts: Int = 4,                      // 1..8 parallel parts per file
    val downloadConcurrent: Int = 3,                 // 1..5 files at once
    val downloadLimitKbps: Int = 0,                  // 0 = unlimited
    val downloadAutoSort: Boolean = true,            // sort finished files into category folders
    val ttsRate: Int = 100,                          // text-to-speech speed, % (50..300)
    val ttsPitch: Int = 100,                         // pitch, % (50..200)
    val ttsVoice: String = "",                       // voice name; empty = system default for the page language
    val videoRate: Int = 100,                        // remembered playback speed, % (50..300)
    val videoAutoFullscreen: Boolean = false,        // enter fullscreen when the user starts a video
    val videoGestures: Boolean = true,               // brightness / volume / seek swipes in fullscreen
    val videoPip: Boolean = true,                    // picture-in-picture when leaving the app during fullscreen video
    val videoBackground: Boolean = true,             // keep audio playing when the app is backgrounded
    val aiModel: String = AiModels.DEFAULT,          // Claude model id used by the page assistant
    val aiConsent: Boolean = false,                  // user agreed that page text is sent to the Anthropic API
) {
    fun downloadConfig() = DownloadConfig(downloadParts, downloadConcurrent, downloadLimitKbps, downloadAutoSort).normalized()

    fun toJson(): String = Json.stringify(
        linkedMapOf(
            "homepage" to homepage, "searchEngine" to searchEngine, "httpsOnly" to httpsOnly,
            "httpsExceptions" to httpsExceptions, "sendGpc" to sendGpc, "blockTrackers" to blockTrackers,
            "blockThirdPartyCookies" to blockThirdPartyCookies, "restoreSession" to restoreSession,
            "clearDataOnExit" to clearDataOnExit, "translateTarget" to translateTarget,
            "translateOffer" to translateOffer, "safeBrowsing" to safeBrowsing, "sleepingTabs" to sleepingTabs,
            "sleepAfterMinutes" to sleepAfterMinutes, "themeMode" to themeMode, "accentColor" to accentColor,
            "textZoom" to textZoom, "torSocks" to torSocks, "startBackground" to startBackground,
            "backgroundDim" to backgroundDim, "backgroundImage" to backgroundImage, "backgroundFit" to backgroundFit,
            "backgroundZoom" to backgroundZoom, "backgroundPosX" to backgroundPosX, "backgroundPosY" to backgroundPosY,
            "backgroundBlur" to backgroundBlur, "forceZoom" to forceZoom, "offerSavePasswords" to offerSavePasswords,
            "profiles" to profiles, "fingerprintProtection" to fingerprintProtection,
            "approximateLocation" to approximateLocation, "permissionAutoRevokeDays" to permissionAutoRevokeDays,
            "downloadParts" to downloadParts, "downloadConcurrent" to downloadConcurrent,
            "downloadLimitKbps" to downloadLimitKbps, "downloadAutoSort" to downloadAutoSort,
            "ttsRate" to ttsRate, "ttsPitch" to ttsPitch, "ttsVoice" to ttsVoice,
            "videoRate" to videoRate, "videoAutoFullscreen" to videoAutoFullscreen, "videoGestures" to videoGestures,
            "videoPip" to videoPip, "videoBackground" to videoBackground,
            "aiModel" to aiModel, "aiConsent" to aiConsent,
        )
    )

    companion object {
        private val hex = Regex("^#[0-9a-fA-F]{6}$")

        /** Tolerant load: wrong types and out-of-range values fall back to defaults. */
        fun fromJson(json: String): Settings {
            val o = Json.parseOrNull(json).asObject() ?: return Settings()
            val d = Settings()
            val homepage = o["homepage"].asString(d.homepage)
            val engine = o["searchEngine"].asString(d.searchEngine)
            val theme = o["themeMode"].asString(d.themeMode)
            val target = o["translateTarget"].asString(d.translateTarget)
            val accent = o["accentColor"].asString(d.accentColor)
            return Settings(
                homepage = if (homepage.isEmpty() || ParsedUrl.parse(homepage)?.isHttp == true) homepage else "",
                searchEngine = if (UrlUtils.isValidSearchTemplate(engine)) engine else d.searchEngine,
                httpsOnly = o["httpsOnly"].asBool(d.httpsOnly),
                httpsExceptions = o["httpsExceptions"].asList().orEmpty()
                    .mapNotNull { (it as? String)?.let(UrlUtils::normalizeHost)?.takeIf(String::isNotEmpty) }.distinct(),
                sendGpc = o["sendGpc"].asBool(d.sendGpc),
                blockTrackers = o["blockTrackers"].asBool(d.blockTrackers),
                blockThirdPartyCookies = o["blockThirdPartyCookies"].asBool(d.blockThirdPartyCookies),
                restoreSession = o["restoreSession"].asBool(d.restoreSession),
                clearDataOnExit = o["clearDataOnExit"].asBool(d.clearDataOnExit),
                translateTarget = if (Translate.isSupportedLanguage(target)) target else d.translateTarget,
                translateOffer = o["translateOffer"].asBool(d.translateOffer),
                safeBrowsing = o["safeBrowsing"].asBool(d.safeBrowsing),
                sleepingTabs = o["sleepingTabs"].asBool(d.sleepingTabs),
                sleepAfterMinutes = o["sleepAfterMinutes"].asInt(d.sleepAfterMinutes).coerceIn(1, 240),
                themeMode = if (theme in setOf("system", "light", "dark")) theme else d.themeMode,
                accentColor = if (hex.matches(accent)) accent else d.accentColor,
                textZoom = o["textZoom"].asInt(d.textZoom).coerceIn(50, 200),
                torSocks = o["torSocks"].asString(d.torSocks).takeIf { UrlUtils.parseHostPort(it) != null } ?: d.torSocks,
                startBackground = o["startBackground"].asString(d.startBackground).takeIf { it in Backgrounds.ids } ?: d.startBackground,
                backgroundDim = o["backgroundDim"].asInt(d.backgroundDim).coerceIn(0, 80),
                backgroundImage = o["backgroundImage"].asString(d.backgroundImage).takeIf { it.isEmpty() || BackgroundFit.isValidName(it) } ?: d.backgroundImage,
                backgroundFit = o["backgroundFit"].asString(d.backgroundFit).takeIf { it in BackgroundFit.modes } ?: d.backgroundFit,
                backgroundZoom = o["backgroundZoom"].asInt(d.backgroundZoom).coerceIn(100, 300),
                backgroundPosX = o["backgroundPosX"].asInt(d.backgroundPosX).coerceIn(0, 100),
                backgroundPosY = o["backgroundPosY"].asInt(d.backgroundPosY).coerceIn(0, 100),
                backgroundBlur = o["backgroundBlur"].asInt(d.backgroundBlur).coerceIn(0, 20),
                forceZoom = o["forceZoom"].asBool(d.forceZoom),
                offerSavePasswords = o["offerSavePasswords"].asBool(d.offerSavePasswords),
                profiles = o["profiles"].asList().orEmpty().mapNotNull { (it as? String)?.takeIf(ProfileNames::isValid) }.distinct().take(ProfileNames.MAX),
                fingerprintProtection = o["fingerprintProtection"].asBool(d.fingerprintProtection),
                approximateLocation = o["approximateLocation"].asBool(d.approximateLocation),
                permissionAutoRevokeDays = o["permissionAutoRevokeDays"].asInt(d.permissionAutoRevokeDays).coerceIn(0, 365),
                downloadParts = o["downloadParts"].asInt(d.downloadParts).coerceIn(1, DownloadConfig.MAX_PARTS),
                downloadConcurrent = o["downloadConcurrent"].asInt(d.downloadConcurrent).coerceIn(1, DownloadConfig.MAX_CONCURRENT),
                downloadLimitKbps = o["downloadLimitKbps"].asInt(d.downloadLimitKbps).coerceIn(0, DownloadConfig.MAX_LIMIT_KBPS),
                downloadAutoSort = o["downloadAutoSort"].asBool(d.downloadAutoSort),
                ttsRate = o["ttsRate"].asInt(d.ttsRate).coerceIn(SpeechRate.MIN, SpeechRate.MAX),
                ttsPitch = o["ttsPitch"].asInt(d.ttsPitch).coerceIn(50, 200),
                ttsVoice = o["ttsVoice"].asString(d.ttsVoice).take(120),
                videoRate = o["videoRate"].asInt(d.videoRate).coerceIn(SpeechRate.MIN, SpeechRate.MAX),
                videoAutoFullscreen = o["videoAutoFullscreen"].asBool(d.videoAutoFullscreen),
                videoGestures = o["videoGestures"].asBool(d.videoGestures),
                videoPip = o["videoPip"].asBool(d.videoPip),
                videoBackground = o["videoBackground"].asBool(d.videoBackground),
                aiModel = AiModels.normalize(o["aiModel"].asString(d.aiModel)),
                aiConsent = o["aiConsent"].asBool(d.aiConsent),
            )
        }
    }
}

/** Policy values always win over user values. */
fun Settings.applyPolicy(policy: Policy): Settings = copy(
    homepage = policy.homepage ?: homepage,
    searchEngine = policy.searchEngine ?: searchEngine,
    httpsOnly = policy.httpsOnly ?: httpsOnly,
    clearDataOnExit = policy.clearDataOnExit ?: clearDataOnExit,
)

/** Edited settings minus policy-controlled fields, so policy values never leak into the user's own file. */
fun Settings.withoutPolicyFields(user: Settings, policy: Policy): Settings = copy(
    homepage = if (policy.homepage != null) user.homepage else homepage,
    searchEngine = if (policy.searchEngine != null) user.searchEngine else searchEngine,
    httpsOnly = if (policy.httpsOnly != null) user.httpsOnly else httpsOnly,
    clearDataOnExit = if (policy.clearDataOnExit != null) user.clearDataOnExit else clearDataOnExit,
)

/** Start-page backgrounds. "custom" is the user's own image (stored by the app); "none" is the plain theme colour. */
object Backgrounds {
    /** Drawn by the app itself (Compose Canvas); there is no full-size image for these. */
    val animatedIds: Set<String> = setOf("anim_aurora", "anim_stars", "anim_grid", "anim_waves")
    val ids: Set<String> = setOf("none", "neon_shield", "app_icon", "cyber_grid", "aurora", "circuit", "dawn", "custom") + animatedIds
    val lightIds: Set<String> = setOf("dawn")
}

/** Same alphabet as the desktop `--profile=` argument. */
object ProfileNames {
    const val MAX = 12
    private val pattern = Regex("^[A-Za-z0-9_-]{1,32}$")
    fun isValid(name: String): Boolean = pattern.matches(name)
}
