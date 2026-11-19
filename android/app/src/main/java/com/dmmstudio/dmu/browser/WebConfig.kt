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
    private const val USER_PROFILE_PREFIX = "dmu_p_"

    /** Removes the page's zoom restrictions (user-scalable=no, maximum-scale) so pinch zoom always works. */
    const val FORCE_ZOOM_SCRIPT = """
        (function () {
          function fix() {
            var m = document.querySelector('meta[name=viewport]');
            if (!m) return;
            var c = (m.getAttribute('content') || '').replace(/(^|,)\s*(user-scalable|maximum-scale|minimum-scale)\s*=\s*[^,;]*/gi, '').replace(/^\s*,\s*/, '');
            var next = (c ? c + ', ' : '') + 'user-scalable=yes, maximum-scale=10';
            if (m.getAttribute('content') !== next) m.setAttribute('content', next);
          }
          try { new MutationObserver(fix).observe(document.documentElement, { childList: true, subtree: true, attributes: true, attributeFilter: ['content'] }); } catch (e) {}
          document.addEventListener('DOMContentLoaded', fix);
          fix();
        })();
    """

    /** Reports a submitted login form to the app, which then asks the user before saving anything. */
    const val LOGIN_CAPTURE_SCRIPT = """
        (function () {
          if (!window.dmuVault) return;
          function send(f) {
            try {
              var p = f.querySelector('input[type=password]');
              if (!p || !p.value) return;
              var all = f.querySelectorAll('input'), u = '';
              for (var i = 0; i < all.length; i++) {
                if (all[i] === p) break;
                var t = (all[i].type || 'text').toLowerCase();
                if ((t === 'text' || t === 'email' || t === 'tel') && all[i].value) u = all[i].value;
              }
              window.dmuVault.postMessage(JSON.stringify({ u: u, p: p.value }));
            } catch (e) {}
          }
          document.addEventListener('submit', function (e) { send(e.target); }, true);
          document.addEventListener('click', function (e) {
            var b = e.target && e.target.closest ? e.target.closest('button,input[type=submit]') : null;
            if (b && b.form) send(b.form);
          }, true);
        })();
    """
    const val VAULT_BRIDGE_NAME = "dmuVault"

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

    private fun profileName(mode: TabMode, profile: String = ""): String? = when (mode) {
        TabMode.Normal -> if (profile.isEmpty()) null else USER_PROFILE_PREFIX + profile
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
    fun create(context: MutableContextWrapper, mode: TabMode, settings: Settings, profile: String = ""): WebView {
        val webView = WebView(context)
        profileName(mode, profile)?.let { name ->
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
            val script = buildString {
                if (settings.sendGpc || mode == TabMode.Tor) append(GPC_SCRIPT)
                if (mode == TabMode.Tor) append(NO_WEBRTC_SCRIPT)
                if (settings.forceZoom) append(FORCE_ZOOM_SCRIPT)
                if (settings.fingerprintProtection || settings.approximateLocation) append(shieldScript(context, settings))
                append("\n;").append(videoScript(context, settings))
            }
            if (script.isNotEmpty()) WebViewCompat.addDocumentStartJavaScript(webView, script, setOf("*"))
        }
        return webView
    }

    private var videoTemplate: String? = null

    /** Керування відео: швидкість, перемотування, авто-повноекранний режим (assets/js/video_player.js). */
    fun videoScript(context: Context, settings: Settings): String {
        val template = videoTemplate ?: context.assets.open("js/video_player.js").bufferedReader(Charsets.UTF_8).use { it.readText() }
            .also { videoTemplate = it }
        return template
            .replace("__AUTO__", settings.videoAutoFullscreen.toString())
            .replace("__RATE__", String.format(java.util.Locale.US, "%.2f", settings.videoRate / 100f))
    }

    private var shieldTemplate: String? = null

    /** assets/js/fingerprint.js with its two switches substituted. */
    private fun shieldScript(context: Context, settings: Settings): String {
        val template = shieldTemplate ?: context.applicationContext.assets.open("js/fingerprint.js")
            .bufferedReader(Charsets.UTF_8).use { it.readText() }.also { shieldTemplate = it }
        return template
            .replace("__FP__", settings.fingerprintProtection.toString())
            .replace("__GEO__", settings.approximateLocation.toString())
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

    fun cookieManager(mode: TabMode, profile: String = ""): CookieManager {
        val name = profileName(mode, profile)
        if (name != null && isMultiProfileSupported()) {
            androidx.webkit.ProfileStore.getInstance().getProfile(name)?.cookieManager?.let { return it }
        }
        return CookieManager.getInstance()
    }

    fun webStorage(mode: TabMode, profile: String = ""): android.webkit.WebStorage {
        val name = profileName(mode, profile)
        if (name != null && isMultiProfileSupported()) {
            androidx.webkit.ProfileStore.getInstance().getProfile(name)?.webStorage?.let { return it }
        }
        return android.webkit.WebStorage.getInstance()
    }

    /** Clears cookies and site storage of the main profile and of every user profile. */
    fun clearAllSiteData(userProfiles: List<String>, cookies: Boolean, storage: Boolean) {
        val managers = buildList {
            add(CookieManager.getInstance() to android.webkit.WebStorage.getInstance())
            if (isMultiProfileSupported()) userProfiles.forEach { p ->
                androidx.webkit.ProfileStore.getInstance().getProfile(USER_PROFILE_PREFIX + p)?.let { add(it.cookieManager to it.webStorage) }
            }
        }
        managers.forEach { (cm, ws) ->
            if (cookies) { cm.removeAllCookies(null); cm.flush() }
            if (storage) ws.deleteAllData()
        }
    }

    /** Deletes a user profile with all its data; its tabs must already be destroyed. */
    fun deleteUserProfile(profile: String) {
        if (!isMultiProfileSupported()) return
        val name = USER_PROFILE_PREFIX + profile
        try {
            androidx.webkit.ProfileStore.getInstance().deleteProfile(name)
        } catch (_: Exception) {
            try {
                androidx.webkit.ProfileStore.getInstance().getProfile(name)?.let {
                    it.cookieManager.removeAllCookies(null)
                    it.webStorage.deleteAllData()
                }
            } catch (_: Exception) {
            }
        }
    }

    /** Cookie header for a download request, taken from the same profile the tab uses. */
    fun cookiesFor(webView: WebView, mode: TabMode, url: String, profile: String = ""): String? {
        val name = profileName(mode, profile)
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
