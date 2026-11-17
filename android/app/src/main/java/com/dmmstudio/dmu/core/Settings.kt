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
) {
    fun toJson(): String = Json.stringify(
        linkedMapOf(
            "homepage" to homepage, "searchEngine" to searchEngine, "httpsOnly" to httpsOnly,
            "httpsExceptions" to httpsExceptions, "sendGpc" to sendGpc, "blockTrackers" to blockTrackers,
            "blockThirdPartyCookies" to blockThirdPartyCookies, "restoreSession" to restoreSession,
            "clearDataOnExit" to clearDataOnExit, "translateTarget" to translateTarget,
            "translateOffer" to translateOffer, "safeBrowsing" to safeBrowsing, "sleepingTabs" to sleepingTabs,
            "sleepAfterMinutes" to sleepAfterMinutes, "themeMode" to themeMode, "accentColor" to accentColor,
            "textZoom" to textZoom, "torSocks" to torSocks,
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
