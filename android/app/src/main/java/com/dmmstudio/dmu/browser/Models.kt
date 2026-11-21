package com.dmmstudio.dmu.browser

import android.net.Uri

enum class SitePermission(val key: String, val label: String, val androidPermissions: List<String>) {
    Camera("camera", "Камера", listOf(android.Manifest.permission.CAMERA)),
    Microphone("microphone", "Мікрофон", listOf(android.Manifest.permission.RECORD_AUDIO)),
    Location(
        "geolocation", "Геолокація",
        listOf(android.Manifest.permission.ACCESS_FINE_LOCATION, android.Manifest.permission.ACCESS_COARSE_LOCATION),
    ),
    ProtectedMedia("drm", "Захищений вміст (DRM)", emptyList());

    companion object {
        fun fromKey(key: String): SitePermission? = entries.firstOrNull { it.key == key }
    }
}

class PermissionPrompt(
    val origin: String,
    val permissions: List<SitePermission>,
    val canRemember: Boolean,
    /** (allow, remember, temporaryMs): temporaryMs > 0 grants for a limited time only. */
    val resolve: (allow: Boolean, remember: Boolean, temporaryMs: Long) -> Unit,
) {
    /** A time-limited grant makes sense only for sensors. */
    val canBeTemporary: Boolean
        get() = canRemember && permissions.any { it == SitePermission.Camera || it == SitePermission.Microphone || it == SitePermission.Location }
}

class JsDialogRequest(
    val kind: Kind,
    val origin: String,
    val message: String,
    val defaultValue: String,
    val confirm: (String?) -> Unit,
    val cancel: () -> Unit,
) {
    enum class Kind { Alert, Confirm, Prompt }
}

class DownloadRequest(
    val url: String,
    val fileName: String,
    val mimeType: String,
    val userAgent: String,
    val mode: TabMode,
    val dangerous: Boolean,
)

class ShotResult(val uri: Uri?, val label: String)

class LinkMenu(val url: String?, val imageUrl: String?, val mode: TabMode)

enum class Overlay { None, Tabs, Menu, History, Bookmarks, Settings, Permissions, About, Appearance, SiteData, Profiles, Passwords, Privacy, Qr, Workspaces, Offline, Gestures, Downloads, Assistant, Sync }

/** Result of the navigation policy check, shared by address-bar loads and WebView callbacks. */
sealed interface Nav {
    data object Proceed : Nav
    data object Consumed : Nav
    data class Redirect(val url: String) : Nav
}

class SiteOrigin(val origin: String, val usage: Long)

/** Login form seen on a page; nothing is stored until the user confirms. */
class SavePrompt(val host: String, val username: String, val password: String, val update: Boolean)

/** Один обмін з AI-асистентом: що запитали й що відповіли (відповідь доповнюється під час потоку). */
data class AiTurn(val question: String, val answer: String, val failed: Boolean = false)
