package com.dmmstudio.dmu.browser

import android.annotation.SuppressLint
import android.content.Context
import android.content.MutableContextWrapper
import android.os.Build
import android.webkit.CookieManager
import android.webkit.WebSettings
import android.webkit.WebView
import androidx.core.content.ContextCompat
import androidx.webkit.ProxyConfig
import androidx.webkit.ProxyController
import androidx.webkit.WebViewCompat
import androidx.webkit.WebViewFeature
import com.dmmstudio.dmu.core.Settings
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlin.coroutines.resume

/** WebView creation and hardening; everything that touches WebSettings lives here. */
object WebConfig {
    private const val PRIVATE_PROFILE = "dmu_private"
    private const val TOR_PROFILE = "dmu_tor"

    // Runs before any page script: GPC for sites, and no direct-UDP WebRTC in Tor tabs.
    private const val GPC_SCRIPT = """
        try { Object.defineProperty(Navigator.prototype, 'globalPrivacyControl', { get: function () { return true; }, configurable: true }); } catch (e) {}
        try { Object.defineProperty(Navigator.prototype, 'doNotTrack', { get: function () { return '1'; }, configurable: true }); } catch (e) {}
    """
    private const val NO_WEBRTC_SCRIPT = """
        (function () {
          var names = ['RTCPeerConnection', 'webkitRTCPeerConnection', 'RTCDataChannel', 'RTCSessionDescription'];
          for (var i = 0; i < names.length; i++) { try { Object.defineProperty(window, names[i], { value: undefined, configurable: false, writable: false }); } catch (e) {} }
        })();
    """

    fun isMultiProfileSupported(): Boolean = WebViewFeature.isFeatureSupported(WebViewFeature.MULTI_PROFILE)

    fun isProxyOverrideSupported(): Boolean = WebViewFeature.isFeatureSupported(WebViewFeature.PROXY_OVERRIDE)

    private fun profileName(mode: TabMode): String? = when (mode) {
        TabMode.Normal -> null
        TabMode.Private -> PRIVATE_PROFILE
        TabMode.Tor -> TOR_PROFILE
    }

    /** "Chrome-like" UA: the "; wv" marker and "Version/x.y" make some sites serve degraded pages. */
    fun sanitizeUserAgent(ua: String): String =
        ua.replace("; wv)", ")").replace(Regex(" Version/\\d+(\\.\\d+)*"), "")

    private const val DESKTOP_OS = "X11; Linux x86_64"

    fun desktopUserAgent(ua: String): String =
        sanitizeUserAgent(ua).replace(Regex("\\(Linux; Android[^)]*\\)"), "($DESKTOP_OS)").replace(" Mobile", "")

    /** The context wrapper lets the ViewModel swap the Activity in/out without leaking it. */
    @SuppressLint("SetJavaScriptEnabled")
    fun create(context: MutableContextWrapper, mode: TabMode, settings: Settings): WebView {
        val webView = WebView(context)
        profileName(mode)?.let { name ->
            if (isMultiProfileSupported()) WebViewCompat.setProfile(webView, name)
            else {
                webView.destroy()
                throw IllegalStateException("Ізольовані профілі недоступні в цій версії WebView")
            }
        }
        webView.apply {
            isFocusable = true
            isFocusableInTouchMode = true
            overScrollMode = WebView.OVER_SCROLL_NEVER
            setWebContentsDebuggingEnabledSafe()
        }
        applySettings(webView, mode, settings)

        if (WebViewFeature.isFeatureSupported(WebViewFeature.DOCUMENT_START_SCRIPT)) {
            val script = if (mode == TabMode.Tor) GPC_SCRIPT + NO_WEBRTC_SCRIPT else GPC_SCRIPT
            if (settings.sendGpc || mode == TabMode.Tor) {
                WebViewCompat.addDocumentStartJavaScript(webView, script, setOf("*"))
            }
        }
        return webView
    }

    @SuppressLint("SetJavaScriptEnabled")
    fun applySettings(webView: WebView, mode: TabMode, settings: Settings) {
        webView.settings.apply {
            javaScriptEnabled = true
            domStorageEnabled = true
            databaseEnabled = mode == TabMode.Normal
            allowFileAccess = false
            allowContentAccess = false
            @Suppress("DEPRECATION") allowFileAccessFromFileURLs = false
            @Suppress("DEPRECATION") allowUniversalAccessFromFileURLs = false
            @Suppress("DEPRECATION") savePassword = false
            @Suppress("DEPRECATION") saveFormData = false
            setGeolocationEnabled(true) // every request still goes through the site-permission prompt
            mediaPlaybackRequiresUserGesture = true
            mixedContentMode = WebSettings.MIXED_CONTENT_NEVER_ALLOW
            javaScriptCanOpenWindowsAutomatically = false
            setSupportMultipleWindows(true)
            setSupportZoom(true)
            builtInZoomControls = true
            displayZoomControls = false
            loadWithOverviewMode = true
            useWideViewPort = true
            textZoom = settings.textZoom
            cacheMode = if (mode == TabMode.Normal) WebSettings.LOAD_DEFAULT else WebSettings.LOAD_NO_CACHE
            if (Build.VERSION.SDK_INT >= 26) safeBrowsingEnabled = settings.safeBrowsing
            userAgentString = sanitizeUserAgent(userAgentString)
        }
        val cookies = CookieManager.getInstance()
        cookies.setAcceptThirdPartyCookies(webView, !settings.blockThirdPartyCookies)
    }

    fun setDesktopSite(webView: WebView, enabled: Boolean) {
        val current = webView.settings.userAgentString
        val mobile = sanitizeUserAgent(WebSettings.getDefaultUserAgent(webView.context))
        webView.settings.userAgentString = if (enabled) desktopUserAgent(mobile) else mobile
        webView.settings.useWideViewPort = true
        webView.settings.loadWithOverviewMode = true
        if (current != webView.settings.userAgentString) webView.reload()
    }

    private fun WebView.setWebContentsDebuggingEnabledSafe() {
        // Remote debugging stays off in every build: it exposes page contents to adb.
        WebView.setWebContentsDebuggingEnabled(false)
    }

    /** Cookie header for a download request, taken from the same profile the tab uses. */
    fun cookiesFor(webView: WebView, mode: TabMode, url: String): String? {
        val name = profileName(mode)
        if (name != null && isMultiProfileSupported()) {
            return androidx.webkit.ProfileStore.getInstance().getProfile(name)?.cookieManager?.getCookie(url)
        }
        return CookieManager.getInstance().getCookie(url)
    }

    /** Clears cookies, storage and cache of an isolated profile (called when its last tab closes). */
    fun wipeProfile(mode: TabMode) {
        val name = profileName(mode) ?: return
        if (!isMultiProfileSupported()) return
        try {
            val profile = androidx.webkit.ProfileStore.getInstance().getProfile(name) ?: return
            profile.cookieManager.removeAllCookies(null)
            profile.cookieManager.flush()
            profile.webStorage.deleteAllData()
        } catch (_: Exception) {
            // best effort
        }
    }

    // ---- Tor: SOCKS5 proxy override (process-wide) ----

    /** Applies the SOCKS5 override; resumes with false when WebView cannot do it (fail closed). */
    suspend fun enableProxy(context: Context, host: String, port: Int): Boolean {
        if (!isProxyOverrideSupported()) return false
        return try {
            val hostText = if (host.contains(':')) "[$host]" else host
            val config = ProxyConfig.Builder().addProxyRule("socks5://$hostText:$port").build()
            suspendCancellableCoroutine<Boolean> { cont ->
                ProxyController.getInstance().setProxyOverride(config, ContextCompat.getMainExecutor(context)) {
                    if (cont.isActive) cont.resume(true)
                }
            }
        } catch (_: Exception) {
            false
        }
    }

    suspend fun disableProxy(context: Context) {
        if (!isProxyOverrideSupported()) return
        try {
            suspendCancellableCoroutine<Unit> { cont ->
                ProxyController.getInstance().clearProxyOverride(ContextCompat.getMainExecutor(context)) {
                    if (cont.isActive) cont.resume(Unit)
                }
            }
        } catch (_: Exception) {
            // nothing to clear
        }
    }
}
