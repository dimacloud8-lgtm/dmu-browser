package com.dmmstudio.dmu.browser

import android.os.Bundle
import android.webkit.WebView
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import java.util.concurrent.atomic.AtomicInteger

/** Normal tabs share the persistent profile; Private/Tor tabs use isolated, wiped profiles. */
enum class TabMode { Normal, Private, Tor }

class TabState(
    val id: Long, val mode: TabMode, initialUrl: String = "", initialTitle: String = "",
    /** Extra isolated profile for Normal tabs ("" = main profile). */
    val profile: String = "",
) {
    var url by mutableStateOf(initialUrl)
    var title by mutableStateOf(initialTitle)
    var progress by mutableIntStateOf(100)
    var loading by mutableStateOf(false)
    var canGoBack by mutableStateOf(false)
    var canGoForward by mutableStateOf(false)
    var desktopSite by mutableStateOf(false)
    var readerActive by mutableStateOf(false)
    var crashed by mutableStateOf(false)
    var sleeping by mutableStateOf(false)
    var blockedRequests by mutableIntStateOf(0)

    /** Tab group id ([com.dmmstudio.dmu.core.TabGroups.NO_GROUP] = none). */
    var groupId by mutableIntStateOf(0)

    /** Per-tab text zoom in percent; 0 = use the global setting. */
    var zoom by mutableIntStateOf(0)

    /** Written from WebView's IO threads; copied into [blockedRequests] on the main thread. */
    val blockedCounter = AtomicInteger()

    /** Host of the page being loaded, read on WebView's IO threads to attribute blocked requests. */
    @Volatile var statsHost: String = ""

    /** Third-party hosts already counted for the current page (cleared on each main-frame request). */
    val statsSeen: MutableSet<String> = java.util.concurrent.ConcurrentHashMap.newKeySet()

    /** Page language detected after load; non-null => translation can be offered. */
    var translateOfferFrom by mutableStateOf<String?>(null)
    var translated by mutableStateOf(false)
    var translateBusy by mutableStateOf(false)

    /** Bumped whenever [webView] is created or destroyed so Compose re-attaches the view. */
    var webViewVersion by mutableIntStateOf(0)

    var webView: WebView? = null
    var savedState: Bundle? = null
    var lastActiveMs: Long = System.currentTimeMillis()

    /** One-time token => URL for the "continue over HTTP" interstitial; web pages cannot guess it. */
    var httpFallbackToken: String? = null
    var httpFallbackUrl: String? = null

    /** Host for which the last navigation was upgraded http -> https (to detect HTTPS-only failures). */
    var upgradedHost: String? = null
    var upgradedFromUrl: String? = null

    val isStartPage: Boolean get() = url.isEmpty() && webView == null && savedState == null
    val isIsolated: Boolean get() = mode != TabMode.Normal

    /** History, bookmarks and session are kept only for the main profile's normal tabs. */
    val isRecorded: Boolean get() = mode == TabMode.Normal && profile.isEmpty()
}
