package com.dmmstudio.dmu.browser

import android.app.Activity
import android.app.Application
import android.app.DownloadManager
import android.content.ActivityNotFoundException
import android.content.ClipData
import android.content.ClipDescription
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.MutableContextWrapper
import android.content.pm.PackageManager
import android.content.res.Configuration
import android.net.Uri
import android.graphics.BitmapFactory
import android.os.Build
import android.os.Bundle
import android.os.PersistableBundle
import android.os.Environment
import android.os.Message
import android.os.SystemClock
import android.print.PrintAttributes
import android.print.PrintManager
import android.view.View
import android.view.ViewGroup
import android.webkit.CookieManager
import android.webkit.GeolocationPermissions
import android.webkit.JsPromptResult
import android.webkit.JsResult
import android.webkit.PermissionRequest
import android.webkit.URLUtil
import android.webkit.ValueCallback
import android.webkit.WebChromeClient
import android.webkit.WebResourceRequest
import android.webkit.WebResourceResponse
import android.webkit.WebStorage
import android.webkit.WebView
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.core.content.ContextCompat
import androidx.webkit.WebViewCompat
import androidx.webkit.WebViewFeature
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.dmmstudio.dmu.DmuApplication
import com.dmmstudio.dmu.core.BackgroundFit
import com.dmmstudio.dmu.core.AiKey
import com.dmmstudio.dmu.core.AiMessage
import com.dmmstudio.dmu.core.AiMode
import com.dmmstudio.dmu.core.AiModels
import com.dmmstudio.dmu.core.AiPage
import com.dmmstudio.dmu.core.AiPrompts
import com.dmmstudio.dmu.core.AiThrottle
import com.dmmstudio.dmu.core.AuditEntry
import com.dmmstudio.dmu.core.AuditReport
import com.dmmstudio.dmu.core.FileUtils
import com.dmmstudio.dmu.core.PasswordAudit
import com.dmmstudio.dmu.core.QrContent
import com.dmmstudio.dmu.core.VaultCrypto
import com.dmmstudio.dmu.core.VaultImport
import com.dmmstudio.dmu.core.VaultItem
import com.dmmstudio.dmu.core.HostClassifier
import com.dmmstudio.dmu.core.PrivacyScore
import com.dmmstudio.dmu.core.PrivacyScoring
import com.dmmstudio.dmu.core.SiteSignals
import com.dmmstudio.dmu.core.SiteSummary
import com.dmmstudio.dmu.core.SiteUtils
import com.dmmstudio.dmu.core.HostFilter
import com.dmmstudio.dmu.core.Json
import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asObject
import com.dmmstudio.dmu.core.Json.asString
import com.dmmstudio.dmu.core.Pages
import com.dmmstudio.dmu.core.ParsedUrl
import com.dmmstudio.dmu.core.PermissionRules
import com.dmmstudio.dmu.core.Policy
import com.dmmstudio.dmu.core.ProfileNames
import com.dmmstudio.dmu.core.Reader
import com.dmmstudio.dmu.core.OfflineCatalog
import com.dmmstudio.dmu.core.OfflineEntry
import com.dmmstudio.dmu.core.GestureAction
import com.dmmstudio.dmu.core.GestureConfig
import com.dmmstudio.dmu.core.GestureKind
import com.dmmstudio.dmu.core.Settings
import com.dmmstudio.dmu.core.SplitLayout
import com.dmmstudio.dmu.core.SavedGroup
import com.dmmstudio.dmu.core.SavedTab
import com.dmmstudio.dmu.core.TabGroup
import com.dmmstudio.dmu.core.TabGroups
import com.dmmstudio.dmu.core.Workspace
import com.dmmstudio.dmu.core.WorkspaceStore
import com.dmmstudio.dmu.core.Translate
import com.dmmstudio.dmu.core.UrlUtils
import com.dmmstudio.dmu.core.isNavigationAllowed
import com.dmmstudio.dmu.data.Credential
import com.dmmstudio.dmu.data.PasswordVault
import com.dmmstudio.dmu.data.SessionCodec
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.io.ByteArrayInputStream
import java.io.File
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import java.net.InetSocketAddress
import java.net.Socket
import java.security.SecureRandom

/** Single owner of tabs and every browser decision. WebView callbacks only forward here. */
class BrowserViewModel(application: Application) : AndroidViewModel(application) {
    private val container = (application as DmuApplication).container
    private val app: Application get() = getApplication()

    val settingsFlow = container.settings.effective
    val settings: Settings get() = settingsFlow.value
    val policy: Policy get() = container.policyRepo.policy
    val policyError: String? get() = container.policyRepo.error
    val filter: HostFilter get() = container.filters.filter
    val history get() = container.history
    val bookmarks get() = container.bookmarks
    val permissionRules get() = container.permissions
    fun policyRepo() = container.policyRepo
    fun updateSettings(transform: (Settings) -> Settings) = container.settings.update(transform)
    fun importFilter(text: String, merge: Boolean): String? = container.filters.import(text, merge)

    // ---- observable UI state ----
    val tabs = mutableStateListOf<TabState>()
    /** Хмарна синхронізація (закладки, історія, вкладки, налаштування). */
    val sync = SyncController(container, this)
    var selectedId by mutableLongStateOf(-1L)
        private set
    var overlay by mutableStateOf(Overlay.None)
    var message by mutableStateOf<String?>(null)
    var permissionPrompt by mutableStateOf<PermissionPrompt?>(null)
        private set
    var jsDialog by mutableStateOf<JsDialogRequest?>(null)
        private set
    var downloadRequest by mutableStateOf<DownloadRequest?>(null)
    var linkMenu by mutableStateOf<LinkMenu?>(null)
    var customView by mutableStateOf<View?>(null)
        private set
    var torActive by mutableStateOf(false)
        private set
    var torBusy by mutableStateOf(false)
        private set
    var torHelp by mutableStateOf(false)
    var pendingSelectAfterTorEnd by mutableStateOf<TabState?>(null)
    var findVisible by mutableStateOf(false)
    var findOrdinal by mutableIntStateOf(0)
    var findCount by mutableIntStateOf(0)
    var shot by mutableStateOf<ShotResult?>(null)
    var zoomDialog by mutableStateOf(false)
    var clearDataDialog by mutableStateOf(false)
    var backgroundVersion by mutableIntStateOf(0)
    var siteCookies by mutableStateOf<List<String>>(emptyList())
    var siteOrigins by mutableStateOf<List<SiteOrigin>>(emptyList())
    var vaultItems by mutableStateOf<List<Credential>>(emptyList())
    var savePrompt by mutableStateOf<SavePrompt?>(null)
    var fillChoices by mutableStateOf<List<Credential>?>(null)

    val selected: TabState? get() = tabs.firstOrNull { it.id == selectedId }

    // ---- internals ----
    private var activity: Activity? = null
    private val contextWrappers = ArrayList<MutableContextWrapper>()
    private var nextTabId = 1L
    private val promptQueue = ArrayDeque<PermissionPrompt>()
    private var customViewCallback: WebChromeClient.CustomViewCallback? = null
    private var fileCallback: ValueCallback<Array<Uri>>? = null
    private var lastPopupMs = 0L
    private val sessionHttpExceptions = HashSet<String>()
    private val random = SecureRandom()
    private val assetCache = HashMap<String, String>()

    /** Set by MainActivity. */
    var launchFileChooser: ((Intent) -> Unit)? = null
    var launchVoice: ((Intent) -> Unit)? = null
    var launchAuth: ((Intent) -> Unit)? = null
    /** Returns false when biometrics are unavailable, so the caller falls back to the device credential. */
    var launchBiometric: ((title: String, onResult: (Boolean) -> Unit) -> Boolean)? = null
    var launchExport: ((fileName: String) -> Unit)? = null
    var launchImport: (() -> Unit)? = null
    var requestRuntimePermissions: ((Array<String>, (Boolean) -> Unit) -> Unit)? = null

    // ---------- activity binding ----------

    fun attachActivity(a: Activity) {
        activity = a
        contextWrappers.forEach { it.setBaseContext(a) }
    }

    fun detachActivity(a: Activity) {
        if (activity !== a) return
        activity = null
        contextWrappers.forEach { it.setBaseContext(app) }
    }

    /** [keepPage] = true, коли застосунок згорнуто в PiP: сторінку не зупиняємо, відео має йти далі. */
    fun onForeground(foreground: Boolean, keepPage: Boolean = false) {
        isForeground = foreground
        val current = selected
        if (foreground) {
            stopBackgroundPlayback(pause = false)
            current?.webView?.onResume()
            sync.autoIfDue()
            return
        }
        lockVault()
        CookieManager.getInstance().flush()
        saveSession()
        sync.autoIfDue()
        val tab = current ?: return
        val wv = tab.webView ?: return
        when {
            keepPage -> Unit
            settings.videoBackground -> wv.evaluateJavascript(MEDIA_PLAYING_JS) { raw ->
                if (isForeground) return@evaluateJavascript
                if (raw == "true") startBackgroundPlayback(tab) else wv.onPause()
            }
            else -> wv.onPause()
        }
    }

    // ---------- tabs ----------

    private fun restoreOrStart() {
        loadWorkspaces()
        loadOffline()
        gestureConfig = AtomicFileRead.text(container.gesturesFile)?.let(GestureConfig::fromJson) ?: GestureConfig.DEFAULT
        val saved = if (settings.restoreSession) {
            AtomicFileRead.text(container.sessionFile)?.let(SessionCodec::decode)
        } else null
        if (saved != null && saved.urls.isNotEmpty()) {
            groups = TabGroups.fromJsonList(saved.groups)
            refreshGroups()
            saved.urls.forEachIndexed { i, url ->
                tabs += TabState(nextTabId++, TabMode.Normal, url, saved.titles.getOrElse(i) { "" }).also {
                    it.groupId = saved.assign.getOrElse(i) { 0 }.takeIf { id -> groups.get(id) != null } ?: TabGroups.NO_GROUP
                }
            }
            selectTab(tabs[saved.selected.coerceIn(0, tabs.lastIndex)])
        } else {
            val tab = newTab(TabMode.Normal) ?: return
            val home = settings.homepage
            if (home.isNotEmpty()) navigate(tab, home)
        }
    }

    fun newTab(mode: TabMode, url: String = "", select: Boolean = true, profile: String = ""): TabState? {
        if (mode == TabMode.Private && (!policy.allowPrivateTabs || !WebConfig.isMultiProfileSupported())) {
            toast(if (!policy.allowPrivateTabs) "Приватні вкладки заборонено політикою" else "Приватні вкладки потребують новішого WebView")
            return null
        }
        if (mode == TabMode.Tor && !torActive) return null
        if (mode != TabMode.Tor && torActive) {
            toast("Спершу завершіть Tor-сесію")
            return null
        }
        val tab = TabState(nextTabId++, mode, url, "", profile)
        tabs += tab
        if (select) selectTab(tab)
        return tab
    }

    fun selectTab(tab: TabState) {
        if (torActive && tab.mode != TabMode.Tor) {
            pendingSelectAfterTorEnd = tab
            return
        }
        selectedId = tab.id
        tab.lastActiveMs = System.currentTimeMillis()
        findVisible = false
        if (tab.webView == null && (tab.url.isNotEmpty() || tab.savedState != null)) ensureWebView(tab)
        tab.webView?.onResume()
    }

    fun closeTab(tab: TabState) {
        val index = tabs.indexOf(tab)
        if (index < 0) return
        destroyWebView(tab)
        tabs.removeAt(index)
        split = split.onTabClosed(tab.id)
        val lastOfMode = tabs.none { it.mode == tab.mode }
        if (tab.mode == TabMode.Tor && lastOfMode) {
            // endTorSession removes the proxy last and selects the next tab itself.
            viewModelScope.launch { endTorSession(null) }
            return
        }
        if (tab.mode == TabMode.Private && lastOfMode) WebConfig.wipeProfile(TabMode.Private)

        if (tab.id == selectedId) {
            val next = tabs.filter { it.mode == tab.mode }.let { same -> same.getOrNull(index.coerceAtMost(same.lastIndex)) }
                ?: tabs.firstOrNull()
            if (next != null) selectTab(next) else newTab(if (torActive) TabMode.Tor else TabMode.Normal)
        }
    }

    fun closeAll(mode: TabMode) {
        tabs.filter { it.mode == mode }.toList().forEach { closeTab(it) }
    }

    private fun createWebView(tab: TabState): WebView? {
        tab.webView?.let { return it }
        val wrapper = MutableContextWrapper(activity ?: app)
        contextWrappers += wrapper
        val wv = try {
            WebConfig.create(wrapper, tab.mode, settings, tab.profile)
        } catch (e: Exception) {
            contextWrappers -= wrapper
            toast(e.message ?: "Не вдалося створити вкладку")
            return null
        }
        wv.webViewClient = DmuWebViewClient(this, tab)
        wv.webChromeClient = DmuChromeClient(this, tab)
        wv.setDownloadListener { url, ua, cd, mime, _ -> onDownload(tab, url, ua, cd, mime) }
        wv.setFindListener { ordinal, count, _ -> if (tab.id == selectedId) { findOrdinal = ordinal; findCount = count } }
        wv.setOnLongClickListener { onLongPress(tab, wv) }
        if (tab.desktopSite) WebConfig.setDesktopSite(wv, true)
        if (tab.zoom > 0) wv.settings.textZoom = tab.zoom
        installLoginBridge(tab, wv)
        tab.webView = wv
        tab.sleeping = false
        tab.crashed = false
        tab.webViewVersion++
        return wv
    }

    /** Creates the WebView and restores/loads the tab content (wake-up of sleeping or lazily restored tabs). */
    fun ensureWebView(tab: TabState): WebView? {
        if (tab.webView != null) return tab.webView
        val wv = createWebView(tab) ?: return null
        val state = tab.savedState
        tab.savedState = null
        val restored = state != null && wv.restoreState(state) != null
        if (!restored && tab.url.isNotEmpty()) loadInTab(tab, tab.url)
        return wv
    }

    private fun destroyWebView(tab: TabState) {
        val wv = tab.webView ?: return
        if (speechTab === tab) { speech.stop(); speechTab = null }
        if (aiTab === tab) { resetAssistant(); aiTab = null }
        if (backgroundTab === tab) stopBackgroundPlayback(pause = false)
        tab.webView = null
        try {
            wv.stopLoading()
            (wv.parent as? ViewGroup)?.removeView(wv)
            wv.setDownloadListener(null)
            wv.destroy()
        } catch (_: Exception) {
        }
        tab.webViewVersion++
    }

    private fun sleepTab(tab: TabState) {
        val wv = tab.webView ?: return
        val state = Bundle()
        wv.saveState(state)
        tab.savedState = state
        destroyWebView(tab)
        tab.sleeping = true
    }

    private fun sleepIdleTabs() {
        if (!settings.sleepingTabs) return
        val limit = settings.sleepAfterMinutes * 60_000L
        val now = System.currentTimeMillis()
        tabs.filter { it.id != selectedId && it.webView != null && !it.loading && now - it.lastActiveMs > limit }
            .forEach { sleepTab(it) }
    }

    fun onTrimMemory() {
        tabs.filter { it.id != selectedId && it.webView != null && !it.loading }.forEach { sleepTab(it) }
    }

    fun saveSession() {
        val normal = tabs.filter { it.isRecorded && it.url.isNotEmpty() }
        val index = normal.indexOfFirst { it.id == selectedId }.coerceAtLeast(0)
        val json = SessionCodec.encode(normal.map { it.url }, normal.map { it.title }, index, groups.toJsonList(), normal.map { it.groupId })
        com.dmmstudio.dmu.core.AtomicFile.write(container.sessionFile, if (settings.restoreSession) json else "{}")
        container.history.flush()
        container.bookmarks.flush()
    }

    // ---------- tab groups & workspaces ----------

    private var groups = TabGroups()
    private var workspaces = WorkspaceStore()
    var groupList by mutableStateOf<List<TabGroup>>(emptyList())
        private set
    var workspaceList by mutableStateOf<List<Workspace>>(emptyList())
        private set
    var activeWorkspaceId by mutableStateOf("")
        private set

    private fun refreshGroups() { groupList = groups.groups }

    private fun refreshWorkspaces() {
        workspaceList = workspaces.all
        activeWorkspaceId = workspaces.activeId
    }

    private fun loadWorkspaces() {
        workspaces = AtomicFileRead.text(container.workspacesFile)?.let(WorkspaceStore::fromJson) ?: WorkspaceStore()
        refreshWorkspaces()
    }

    private fun persistWorkspaces() {
        com.dmmstudio.dmu.core.AtomicFile.write(container.workspacesFile, workspaces.toJson())
        refreshWorkspaces()
    }

    fun groupOf(tab: TabState): TabGroup? = groups.get(tab.groupId)

    /** Creates a group and optionally puts [tab] into it. */
    fun createGroup(name: String, color: Int, category: String, tab: TabState?) {
        val group = groups.create(name, color, category) ?: return toast("Не вдалося створити групу (порожня назва або ліміт)")
        refreshGroups()
        tab?.groupId = group.id
        saveSession()
    }

    fun updateGroup(id: Int, name: String, color: Int, category: String) {
        if (!groups.update(id, name, color, category)) return toast("Некоректна назва групи")
        refreshGroups()
        saveSession()
    }

    fun deleteGroup(id: Int) {
        if (!groups.remove(id)) return
        tabs.filter { it.groupId == id }.forEach { it.groupId = TabGroups.NO_GROUP }
        refreshGroups()
        saveSession()
    }

    fun closeGroupTabs(id: Int) {
        tabs.filter { it.groupId == id && it.mode == TabMode.Normal }.toList().forEach { closeTab(it) }
        deleteGroup(id)
    }

    fun setTabGroup(tab: TabState, id: Int) {
        tab.groupId = if (groups.get(id) != null) id else TabGroups.NO_GROUP
        saveSession()
    }

    private fun currentWorkspaceSnapshot(id: String, name: String, color: Int): Workspace {
        val live = tabs.filter { it.isRecorded && WorkspaceStore.isSavable(it.url) }.take(WorkspaceStore.MAX_TABS)
        val usedIds = live.map { it.groupId }.filter { groups.get(it) != null }.distinct()
        val saved = usedIds.mapNotNull { groups.get(it) }.map { SavedGroup(it.name, it.color, it.category) }
        val index = live.indexOfFirst { it.id == selectedId }.coerceAtLeast(0)
        return Workspace(
            id, name, color,
            live.map { SavedTab(it.url, it.title, usedIds.indexOf(it.groupId)) }, saved, index, System.currentTimeMillis(),
        )
    }

    /** Saves the current normal tabs as a new workspace. */
    fun saveWorkspace(name: String, color: Int) {
        val id = workspaces.newId()
        val ws = workspaces.save(currentWorkspaceSnapshot(id, name, color)) ?: return toast("Досягнуто ліміт робочих просторів")
        workspaces.setActive(ws.id)
        persistWorkspaces()
        toast("Простір «${ws.name}» збережено (${ws.tabs.size} вкладок)")
    }

    fun renameWorkspace(id: String, name: String) {
        if (!workspaces.rename(id, name)) return toast("Некоректна назва")
        persistWorkspaces()
    }

    fun deleteWorkspace(id: String) {
        workspaces.remove(id)
        persistWorkspaces()
    }

    /** Stores the current tabs into the active workspace, then replaces them with those of [id]. */
    fun switchWorkspace(id: String) {
        if (torActive) return toast("Спершу завершіть Tor-сесію")
        val target = workspaces.get(id) ?: return
        workspaces.get(workspaces.activeId)?.let { active ->
            workspaces.save(currentWorkspaceSnapshot(active.id, active.name, active.color))
        }
        val old = tabs.filter { it.isRecorded }.toList()
        groups = TabGroups()
        val idMap = target.groups.map { g -> groups.create(g.name, g.color, g.category)?.id ?: TabGroups.NO_GROUP }
        refreshGroups()
        val created = target.tabs.map { t ->
            TabState(nextTabId++, TabMode.Normal, t.url, t.title).also { it.groupId = idMap.getOrElse(t.group) { TabGroups.NO_GROUP } }
        }
        tabs += created
        // New tabs exist first, so closing the old ones never triggers the "last tab" fallback.
        old.forEach { closeTab(it) }
        if (created.isEmpty()) newTab(TabMode.Normal) else selectTab(created[target.selected.coerceIn(0, created.lastIndex)])
        workspaces.setActive(id)
        persistWorkspaces()
        saveSession()
        overlay = Overlay.None
    }

    // ---------- offline mode ----------

    private var offline = OfflineCatalog()
    var offlineEntries by mutableStateOf<List<OfflineEntry>>(emptyList())
        private set
    var offlineHosts by mutableStateOf<List<String>>(emptyList())
        private set
    var offlinePending by mutableStateOf<List<String>>(emptyList())
        private set

    private fun loadOffline() {
        offline = AtomicFileRead.text(container.offlineFile)?.let(OfflineCatalog::fromJson) ?: OfflineCatalog()
        refreshOffline()
    }

    private fun refreshOffline() {
        offlineEntries = offline.all
        offlineHosts = offline.autoHosts
        offlinePending = offline.pending
    }

    private fun persistOffline() {
        com.dmmstudio.dmu.core.AtomicFile.write(container.offlineFile, offline.toJson())
        refreshOffline()
    }

    /** Only files that live directly in the offline folder may be opened through file://. */
    private fun isOfflineFile(url: String): Boolean {
        if (!url.startsWith("file://")) return false
        return try {
            val f = File(android.net.Uri.parse(url).path ?: return false).canonicalFile
            f.parentFile == container.offlineDir.canonicalFile && f.extension == "mht" && f.isFile
        } catch (_: Exception) {
            false
        }
    }

    fun saveOffline(tab: TabState, auto: Boolean = false) {
        val wv = tab.webView ?: return
        if (!tab.isRecorded) { if (!auto) toast("Офлайн-збереження недоступне для приватних вкладок"); return }
        if (!auto && !policy.allowDownloads) return toast("Збереження заборонено політикою")
        val url = tab.url
        if (!OfflineCatalog.isSavable(url)) return
        val dir = container.offlineDir.also { it.mkdirs() }
        val now = System.currentTimeMillis()
        val id = offline.newId(now)
        val file = File(dir, "$id.mht")
        val title = tab.title
        wv.saveWebArchive(file.path, false) { path ->
            if (path == null) {
                file.delete()
                if (!auto) toast("Не вдалося зберегти сторінку")
            } else viewModelScope.launch {
                val removed = offline.add(OfflineEntry(id, url, title, file.name, now, file.length(), auto))
                withContext(Dispatchers.IO) { removed.forEach { File(dir, it.file).delete() } }
                persistOffline()
                if (!auto) toast("Збережено для офлайн-читання")
            }
        }
    }

    fun openOffline(tab: TabState, entry: OfflineEntry) {
        val file = File(container.offlineDir, entry.file)
        if (!file.isFile) return toast("Файл копії не знайдено")
        val wv = tab.webView ?: createWebView(tab) ?: return
        wv.settings.allowFileAccess = true
        tab.readerActive = false
        tab.url = entry.url
        tab.title = entry.title
        wv.loadUrl(android.net.Uri.fromFile(file).toString())
        overlay = Overlay.None
    }

    fun openOfflineInCurrent(entry: OfflineEntry) {
        val tab = selected ?: newTab(TabMode.Normal) ?: return
        if (!tab.isRecorded) { newTab(TabMode.Normal)?.let { openOffline(it, entry) }; return }
        openOffline(tab, entry)
    }

    fun deleteOffline(id: String) {
        val removed = offline.remove(id) ?: return
        File(container.offlineDir, removed.file).delete()
        persistOffline()
    }

    fun clearOffline() {
        val removed = offline.clear()
        removed.forEach { File(container.offlineDir, it.file).delete() }
        persistOffline()
    }

    fun toggleAutoHost(url: String) {
        val host = SiteUtils.siteOf(url)
        if (host.isEmpty()) return
        if (offline.isAutoHost(url)) offline.removeAutoHost(host)
        else if (!offline.addAutoHost(host)) return toast("Некоректний сайт або досягнуто ліміт")
        persistOffline()
    }

    fun isAutoHost(url: String): Boolean = offline.isAutoHost(url)

    fun dropPending(url: String) {
        offline.removePending(url)
        persistOffline()
    }

    // ---------- gestures ----------

    var gestureConfig by mutableStateOf(GestureConfig.DEFAULT)
        private set

    fun updateGestureConfig(config: GestureConfig) {
        gestureConfig = config
        com.dmmstudio.dmu.core.AtomicFile.write(container.gesturesFile, config.toJson())
    }

    fun performGesture(kind: GestureKind) {
        val tab = selected ?: return
        val sameMode = tabs.filter { it.mode == tab.mode }
        val pos = sameMode.indexOf(tab)
        when (gestureConfig.actionFor(kind)) {
            GestureAction.None -> Unit
            GestureAction.Back -> goBack(tab)
            GestureAction.Forward -> goForward(tab)
            GestureAction.NewTab -> newTab(tab.mode)
            GestureAction.CloseTab -> closeTab(tab)
            GestureAction.Reload -> reload(tab)
            GestureAction.NextTab -> sameMode.getOrNull((pos + 1) % sameMode.size.coerceAtLeast(1))?.let(::selectTab)
            GestureAction.PreviousTab -> sameMode.getOrNull((pos - 1 + sameMode.size) % sameMode.size.coerceAtLeast(1))?.let(::selectTab)
            GestureAction.Home -> settings.homepage.takeIf { it.isNotEmpty() }?.let { navigate(tab, it) }
            GestureAction.ShowTabs -> overlay = Overlay.Tabs
        }
    }

    // ---------- split view ----------

    var split by mutableStateOf(SplitLayout.OFF)
        private set

    /** True when the selected tab is one of the two panes. */
    val splitVisible: Boolean get() = split.active && (selectedId == split.primaryId || selectedId == split.secondaryId)

    fun openSplitNew(): TabState? {
        val current = selected ?: return null
        if (current.mode != TabMode.Normal && current.mode != TabMode.Private) { toast("Розділення недоступне для Tor"); return null }
        val other = newTab(current.mode, select = false) ?: return null
        split = split.open(current.id, other.id)
        ensureWebView(other)
        return other
    }

    fun toggleSplit() {
        if (split.active) closeSplit() else openSplitNew()
    }

    /** Ends the split; both tabs stay open. */
    fun closeSplit() { split = SplitLayout.OFF.copy(orientation = split.orientation, ratio = split.ratio) }

    fun swapSplit() { split = split.swap() }
    fun toggleSplitOrientation() { split = split.toggleOrientation() }
    fun setSplitRatio(ratio: Float) { split = split.withRatio(ratio) }

    // ---------- navigation ----------

    private fun privacyHeaders(): Map<String, String> =
        if (settings.sendGpc) mapOf("Sec-GPC" to "1", "DNT" to "1") else emptyMap()

    fun navigate(tab: TabState, input: String) {
        val url = UrlUtils.fromUserInput(input, settings.searchEngine)
        if (url.isNotEmpty()) loadInTab(tab, url)
    }

    fun loadInTab(tab: TabState, url: String) {
        val wv = tab.webView ?: createWebView(tab) ?: return
        tab.readerActive = false
        tab.translated = false
        tab.translateOfferFrom = null
        tab.url = url
        when (val nav = decideNavigation(tab, url, "GET", true)) {
            Nav.Consumed -> return
            is Nav.Redirect -> wv.loadUrl(nav.url, privacyHeaders())
            Nav.Proceed -> wv.loadUrl(url, privacyHeaders())
        }
    }

    fun reload(tab: TabState) {
        val wv = tab.webView
        if (wv == null) ensureWebView(tab) else if (tab.loading) wv.stopLoading() else wv.reload()
    }

    /** Reads the real history state from the WebView; cached flags alone go stale on SPA/pushState and cached navigations. */
    fun syncNav(tab: TabState, view: WebView? = tab.webView) {
        val wv = view ?: return
        tab.canGoBack = wv.canGoBack()
        tab.canGoForward = wv.canGoForward()
    }

    fun goBack(tab: TabState): Boolean {
        val wv = ensureWebView(tab) ?: return false
        if (!wv.canGoBack()) return false
        tab.readerActive = false
        wv.goBack()
        wv.post { syncNav(tab, wv) }
        return true
    }

    fun goForward(tab: TabState): Boolean {
        val wv = ensureWebView(tab) ?: return false
        if (!wv.canGoForward()) return false
        tab.readerActive = false
        wv.goForward()
        wv.post { syncNav(tab, wv) }
        return true
    }

    fun openUrl(url: String) {
        val mode = if (torActive) TabMode.Tor else TabMode.Normal
        // Reuse an empty start-page tab instead of stacking blank tabs on cold start.
        val tab = selected?.takeIf { it.isStartPage && it.mode == mode } ?: newTab(mode) ?: return
        navigate(tab, url)
    }

    /** One policy check for every main-frame navigation (address bar, links, redirects). */
    private fun decideNavigation(tab: TabState, url: String, method: String, userInitiated: Boolean): Nav {
        if (url.startsWith(Pages.ACTION_PREFIX)) {
            handleAction(tab, url)
            return Nav.Consumed
        }
        if (policyError != null) {
            showPage(tab, Pages.policyInvalid(policyError.orEmpty()))
            return Nav.Consumed
        }
        if (UrlUtils.isExternalScheme(url)) {
            if (userInitiated) openExternal(url)
            return Nav.Consumed
        }
        if (isOfflineFile(url)) return Nav.Proceed
        val parsed = ParsedUrl.parse(url) ?: return Nav.Consumed
        if (parsed.scheme == "data" || !UrlUtils.isMainFrameSchemeAllowed(url)) return Nav.Consumed
        if (!parsed.isHttp) return Nav.Proceed

        val host = UrlUtils.normalizeHost(parsed.host)
        if (!policy.isNavigationAllowed(url)) {
            showPage(tab, Pages.blockedByPolicy(url))
            return Nav.Consumed
        }
        if (filter.isBlocked(host, settings.blockTrackers)) {
            showPage(tab, Pages.blockedByFilter(url))
            return Nav.Consumed
        }
        val exception = UrlUtils.hostInSet(host, settings.httpsExceptions.toSet()) || host in sessionHttpExceptions
        if (settings.httpsOnly && parsed.scheme == "http" && method == "GET" &&
            !UrlUtils.isLocalOrPrivateHost(host) && !exception
        ) {
            tab.upgradedHost = host
            tab.upgradedFromUrl = url
            return Nav.Redirect(parsed.withScheme("https").toString())
        }
        return Nav.Proceed
    }

    fun onOverrideUrlLoading(
        tab: TabState, view: WebView, url: String, method: String, hasGesture: Boolean, headers: Map<String, String>,
    ): Boolean {
        tab.readerActive = false
        return when (val nav = decideNavigation(tab, url, method, hasGesture)) {
            Nav.Consumed -> true
            is Nav.Redirect -> { view.loadUrl(nav.url, privacyHeaders()); true }
            // Never re-issue link clicks with loadUrl: that rewrites WebView's back stack and makes Back leave the app.
            Nav.Proceed -> false
        }
    }

    // ---------- privacy statistics ----------

    val stats get() = container.stats

    /** Runs on WebView's IO thread: blocks filtered hosts and attributes everything to the visited site. */
    fun interceptRequest(tab: TabState, request: WebResourceRequest): WebResourceResponse? {
        val host = UrlUtils.normalizeHost(request.url.host.orEmpty())
        val record = !tab.isIsolated
        if (request.isForMainFrame) {
            tab.statsHost = SiteUtils.siteOf(host)
            tab.statsSeen.clear()
        }
        val page = tab.statsHost
        if (host.isNotEmpty() && filter.isBlocked(host, settings.blockTrackers)) {
            tab.blockedCounter.incrementAndGet()
            if (record && page.isNotEmpty()) container.stats.blocked(page, HostClassifier.classify(host))
            return WebResourceResponse("text/plain", "utf-8", 403, "Blocked", emptyMap(), ByteArrayInputStream(ByteArray(0)))
        }
        if (record && page.isNotEmpty() && host.isNotEmpty() && SiteUtils.isThirdParty(page, host) && tab.statsSeen.add(host)) {
            container.stats.thirdParty(page, host)
            val cookies = WebConfig.cookieManager(tab.mode, tab.profile).getCookie(request.url.toString())
            if (!cookies.isNullOrEmpty()) container.stats.cookie(page, host)
        }
        return null
    }

    /** Fingerprinting markers emitted by assets/js/fingerprint.js through the console. */
    fun onConsole(tab: TabState, message: String) {
        if (!message.startsWith("dmu-fp:") || tab.isIsolated || tab.statsHost.isEmpty()) return
        container.stats.fingerprint(tab.statsHost)
    }

    private fun recordPage(tab: TabState, url: String) {
        val parsed = ParsedUrl.parse(url)?.takeIf { it.isHttp } ?: return
        val site = SiteUtils.siteOf(parsed.host)
        tab.statsHost = site
        if (!tab.isIsolated) container.stats.page(site, url.startsWith("https://", ignoreCase = true))
    }

    /** Privacy score of the page shown in [tab] over the last 30 days of data. */
    fun siteScore(tab: TabState): Pair<SiteSummary?, PrivacyScore>? {
        val parsed = ParsedUrl.parse(tab.url)?.takeIf { it.isHttp } ?: return null
        val site = SiteUtils.siteOf(parsed.host)
        val summary = container.stats.siteSummary(site)
        val origin = PermissionRules.originOf(tab.url)
        val sensitive = if (origin == null) 0 else SitePermission.entries.count { container.permissions.get(origin, it.key) == true && it != SitePermission.ProtectedMedia }
        val c = summary?.counts
        val score = PrivacyScoring.compute(
            SiteSignals(
                secure = tab.url.startsWith("https://", ignoreCase = true),
                trackersBlocked = c?.trackers ?: 0, adsBlocked = c?.ads ?: 0,
                thirdPartyHosts = summary?.thirdParties?.size ?: 0, thirdPartyCookies = c?.cookies ?: 0,
                fingerprintAttempts = c?.fingerprint ?: 0, sensitivePermissions = sensitive,
            )
        )
        return summary to score
    }

    /** Score for a stored site summary (permissions are not part of historical data). */
    fun scoreOf(summary: SiteSummary): PrivacyScore {
        val c = summary.counts
        return PrivacyScoring.compute(
            SiteSignals(
                secure = c.insecurePages == 0, trackersBlocked = c.trackers, adsBlocked = c.ads,
                thirdPartyHosts = summary.thirdParties.size, thirdPartyCookies = c.cookies, fingerprintAttempts = c.fingerprint,
            )
        )
    }

    private fun sweepPermissions() {
        val revoked = container.permissions.sweep(settings.permissionAutoRevokeDays)
        if (revoked.isNotEmpty()) toast("Скасовано невикористані дозволи: ${revoked.size}")
    }

    private fun showPage(tab: TabState, html: String) {
        val wv = tab.webView ?: return
        tab.loading = false
        wv.loadDataWithBaseURL(null, html, "text/html", "utf-8", null)
    }

    private fun handleAction(tab: TabState, url: String) {
        when {
            url == Pages.ACTION_RELOAD -> tab.url.takeIf { it.isNotEmpty() }?.let { loadInTab(tab, it) }
            url.startsWith(Pages.ACTION_ALLOW_HTTP) -> {
                val token = url.removePrefix(Pages.ACTION_ALLOW_HTTP)
                val target = tab.httpFallbackUrl
                if (token.isNotEmpty() && token == tab.httpFallbackToken && target != null) {
                    tab.httpFallbackToken = null
                    ParsedUrl.parse(target)?.let { sessionHttpExceptions += UrlUtils.normalizeHost(it.host) }
                    loadInTab(tab, target)
                }
            }
        }
    }

    // ---------- page events ----------

    fun onPageStarted(tab: TabState, view: WebView, url: String) {
        tab.loading = true
        tab.progress = 0
        tab.crashed = false
        if (ParsedUrl.parse(url)?.isHttp == true) tab.url = url
        tab.canGoBack = view.canGoBack()
        tab.canGoForward = view.canGoForward()
    }

    fun onProgress(tab: TabState, progress: Int) {
        tab.progress = progress
        syncNav(tab)
        tab.blockedRequests = tab.blockedCounter.get()
    }

    fun onTitle(tab: TabState, title: String) {
        if (title.isBlank() || title.startsWith("data:") || title == "about:blank") return
        tab.title = title
        if (tab.isRecorded && policy.allowHistory && ParsedUrl.parse(tab.url)?.isHttp == true) {
            container.history.updateTitle(tab.url, title)
        }
    }

    fun onUrlChanged(tab: TabState, view: WebView, url: String) {
        if (ParsedUrl.parse(url)?.isHttp == true) tab.url = url
        syncNav(tab, view)
        // The history entry is committed after this callback fires; re-read once it has settled.
        view.post { syncNav(tab, view) }
    }

    fun onPageFinished(tab: TabState, view: WebView, url: String) {
        tab.loading = false
        tab.progress = 100
        tab.blockedRequests = tab.blockedCounter.get()
        tab.canGoBack = view.canGoBack()
        tab.canGoForward = view.canGoForward()
        val current = view.url ?: url
        if (isOfflineFile(current)) {
            view.settings.allowFileAccess = false
            return
        }
        if (ParsedUrl.parse(current)?.isHttp != true) return
        recordPage(tab, current)
        if (tab.isRecorded && OfflineCatalog.isSavable(current) && offline.shouldAutoSave(current, System.currentTimeMillis())) saveOffline(tab, auto = true)
        if (settings.forceZoom && !WebViewFeature.isFeatureSupported(WebViewFeature.DOCUMENT_START_SCRIPT)) {
            view.evaluateJavascript(WebConfig.FORCE_ZOOM_SCRIPT, null)
        }
        tab.url = current
        tab.upgradedHost = null
        if (tab.isRecorded && policy.allowHistory) container.history.upsert(current, tab.title)
        if (tab.mode != TabMode.Tor && settings.translateOffer && !tab.translated) {
            view.evaluateJavascript("document.documentElement.lang||''") { raw ->
                val lang = Json.parseOrNull(raw ?: "null") as? String ?: ""
                tab.translateOfferFrom = if (Translate.needsTranslation(lang, settings.translateTarget)) lang else null
            }
        }
    }

    fun onMainFrameError(tab: TabState, view: WebView, url: String, code: Int, description: String) {
        tab.loading = false
        if (code == android.webkit.WebViewClient.ERROR_FAILED_SSL_HANDSHAKE) {
            showPage(tab, Pages.insecureConnection(url))
            return
        }
        val host = UrlUtils.normalizeHost(ParsedUrl.parse(url)?.host.orEmpty())
        val connectionFailure = code == android.webkit.WebViewClient.ERROR_CONNECT || code == android.webkit.WebViewClient.ERROR_TIMEOUT
        val offlineFailure = connectionFailure || code == android.webkit.WebViewClient.ERROR_HOST_LOOKUP
        if (offlineFailure && tab.isRecorded && tab.upgradedHost != host) {
            val copy = offline.findByUrl(url)
            if (copy != null && File(container.offlineDir, copy.file).isFile) {
                toast("Немає мережі — відкрито збережену копію")
                openOffline(tab, copy)
                return
            }
            if (offline.enqueue(url)) persistOffline()
        }
        val from = tab.upgradedFromUrl
        if (connectionFailure && tab.upgradedHost == host && from != null) {
            val token = ByteArray(16).also(random::nextBytes).joinToString("") { "%02x".format(it) }
            tab.httpFallbackToken = token
            tab.httpFallbackUrl = from
            showPage(tab, Pages.httpsOnlyFailed(host, token))
        } else if (code != android.webkit.WebViewClient.ERROR_UNSUPPORTED_SCHEME) {
            showPage(tab, Pages.error(description.ifBlank { "Помилка мережі ($code)" }, url))
        }
    }

    fun onSslError(tab: TabState, view: WebView, url: String) {
        tab.loading = false
        showPage(tab, Pages.insecureConnection(url))
    }

    fun onRenderProcessGone(tab: TabState) {
        tab.crashed = true
        tab.loading = false
        destroyWebView(tab)
    }

    // ---------- popups, fullscreen, dialogs, files ----------

    fun onCreateWindow(parent: TabState, userGesture: Boolean, msg: Message): Boolean {
        val now = SystemClock.elapsedRealtime()
        if (!userGesture || now - lastPopupMs < 1_000) return false
        lastPopupMs = now
        val tab = newTab(parent.mode) ?: return false
        val wv = createWebView(tab) ?: return false
        (msg.obj as WebView.WebViewTransport).webView = wv
        msg.sendToTarget()
        return true
    }

    fun onCloseWindow(window: WebView) {
        tabs.firstOrNull { it.webView === window }?.let { closeTab(it) }
    }

    fun enterFullscreen(view: View, callback: WebChromeClient.CustomViewCallback) {
        customViewCallback?.onCustomViewHidden()
        customView = view
        customViewCallback = callback
    }

    fun exitFullscreen() {
        customView = null
        customViewCallback?.onCustomViewHidden()
        customViewCallback = null
    }

    fun showJsDialog(kind: JsDialogRequest.Kind, url: String, message: String, default: String, result: JsResult, prompt: JsPromptResult?): Boolean {
        jsDialog?.cancel?.invoke()
        val origin = PermissionRules.originOf(url) ?: url
        jsDialog = JsDialogRequest(
            kind, origin, message, default,
            confirm = { text -> jsDialog = null; if (prompt != null) prompt.confirm(text ?: "") else result.confirm() },
            cancel = { jsDialog = null; result.cancel() },
        )
        return true
    }

    fun onFileChooser(callback: ValueCallback<Array<Uri>>, params: WebChromeClient.FileChooserParams): Boolean {
        fileCallback?.onReceiveValue(null)
        fileCallback = callback
        val launcher = launchFileChooser
        if (launcher == null) {
            fileCallback = null
            callback.onReceiveValue(null)
            return false
        }
        return try {
            launcher(params.createIntent())
            true
        } catch (_: ActivityNotFoundException) {
            fileCallback = null
            callback.onReceiveValue(null)
            false
        }
    }

    fun onFileChooserResult(resultCode: Int, data: Intent?) {
        fileCallback?.onReceiveValue(WebChromeClient.FileChooserParams.parseResult(resultCode, data))
        fileCallback = null
    }

    // ---------- site permissions ----------

    fun onWebPermission(tab: TabState, request: PermissionRequest) {
        val origin = PermissionRules.originOf(request.origin.toString())
        val pairs = request.resources.mapNotNull { r ->
            when (r) {
                PermissionRequest.RESOURCE_VIDEO_CAPTURE -> r to SitePermission.Camera
                PermissionRequest.RESOURCE_AUDIO_CAPTURE -> r to SitePermission.Microphone
                PermissionRequest.RESOURCE_PROTECTED_MEDIA_ID -> r to SitePermission.ProtectedMedia
                else -> null
            }
        }
        if (origin == null || pairs.isEmpty() || tab.mode == TabMode.Tor) {
            request.deny()
            return
        }
        decide(tab, origin, pairs.map { it.second }) { allow ->
            if (!allow) request.deny()
            else ensureRuntime(pairs.map { it.second }) { ok ->
                if (ok) request.grant(pairs.map { it.first }.toTypedArray()) else request.deny()
            }
        }
    }

    fun onGeolocation(tab: TabState, origin: String, callback: GeolocationPermissions.Callback) {
        val normalized = PermissionRules.originOf(origin)
        if (normalized == null || tab.mode == TabMode.Tor) {
            callback.invoke(origin, false, false)
            return
        }
        decide(tab, normalized, listOf(SitePermission.Location)) { allow ->
            if (!allow) callback.invoke(origin, false, false)
            else ensureRuntime(listOf(SitePermission.Location)) { ok -> callback.invoke(origin, ok, false) }
        }
    }

    private fun decide(tab: TabState, origin: String, perms: List<SitePermission>, done: (Boolean) -> Unit) {
        val remembered = perms.map { container.permissions.get(origin, it.key) }
        if (remembered.any { it == false }) return done(false)
        if (remembered.all { it == true }) {
            perms.forEach { container.permissions.touch(origin, it.key) }
            return done(true)
        }
        val canRemember = tab.isRecorded
        val prompt = PermissionPrompt(origin, perms, canRemember) { allow, remember, temporaryMs ->
            if (remember && canRemember) perms.forEach { container.permissions.set(origin, it.key, allow, if (allow) temporaryMs else 0L) }
            nextPrompt()
            done(allow)
        }
        promptQueue.addLast(prompt)
        if (permissionPrompt == null) nextPrompt()
    }

    private fun nextPrompt() {
        permissionPrompt = promptQueue.removeFirstOrNull()
    }

    private fun ensureRuntime(perms: List<SitePermission>, done: (Boolean) -> Unit) {
        val needed = perms.flatMap { it.androidPermissions }.distinct()
        if (needed.isEmpty()) return done(true)
        fun granted(p: String) = ContextCompat.checkSelfPermission(app, p) == PackageManager.PERMISSION_GRANTED
        val ok = perms.all { sp -> sp.androidPermissions.isEmpty() || sp.androidPermissions.any(::granted) }
        if (ok) return done(true)
        val requester = requestRuntimePermissions ?: return done(false)
        requester(needed.toTypedArray()) { done(perms.all { sp -> sp.androidPermissions.isEmpty() || sp.androidPermissions.any(::granted) }) }
    }

    // ---------- downloads ----------

    fun onDownload(tab: TabState, url: String, userAgent: String, contentDisposition: String?, mime: String?) {
        if (!policy.allowDownloads) return toast("Завантаження заборонено політикою")
        if (tab.mode == TabMode.Tor) return toast("У Tor-вкладці завантаження вимкнено: системний менеджер обходить Tor")
        if (ParsedUrl.parse(url)?.isHttp != true) return toast("Цей тип посилання не можна завантажити")
        val name = FileUtils.sanitizeFileName(URLUtil.guessFileName(url, contentDisposition, mime))
        val request = DownloadRequest(url, name, mime ?: "application/octet-stream", userAgent, tab.mode, FileUtils.isDangerousFileName(name))
        if (request.dangerous) downloadRequest = request else startDownload(tab, request)
    }

    fun startDownload(tab: TabState?, request: DownloadRequest) {
        downloadRequest = null
        try {
            val cookies = tab?.webView?.let { WebConfig.cookiesFor(it, request.mode, request.url, tab.profile) }
            val info = com.dmmstudio.dmu.data.DownloadRequestInfo(request.userAgent, cookies, tab?.url?.takeIf { it.startsWith("http") })
            // Приватні вкладки не залишають слідів у списку завантажень після перезапуску.
            val persist = tab?.isRecorded != false
            ensureNotificationPermission {
                val id = container.downloads.enqueue(request.url, request.fileName, request.mimeType, info, persist)
                toast(if (id != null) "Завантаження: ${request.fileName}" else "Не вдалося почати завантаження")
            }
        } catch (e: Exception) {
            toast("Не вдалося почати завантаження")
        }
    }

    fun confirmDownload() { downloadRequest?.let { startDownload(selected, it) } }

    private var askedNotifications = false

    /** Сповіщення з прогресом потребують дозволу на Android 13+; без нього завантаження все одно працює. */
    private fun ensureNotificationPermission(then: () -> Unit) {
        val permission = android.Manifest.permission.POST_NOTIFICATIONS
        if (android.os.Build.VERSION.SDK_INT < 33 || askedNotifications ||
            ContextCompat.checkSelfPermission(app, permission) == PackageManager.PERMISSION_GRANTED) return then()
        askedNotifications = true
        val requester = requestRuntimePermissions ?: return then()
        requester(arrayOf(permission)) { then() }
    }

    val downloads: List<com.dmmstudio.dmu.core.DownloadTask> get() = container.downloads.tasks
    fun pauseDownload(id: String) = container.downloads.pause(id)
    fun resumeDownload(id: String) = container.downloads.resume(id)
    fun cancelDownload(id: String) = container.downloads.cancel(id)
    fun removeDownload(id: String) = container.downloads.remove(id)
    fun clearFinishedDownloads() = container.downloads.clearFinished()
    fun pauseAllDownloads() = container.downloads.pauseAll()
    fun applyDownloadConfig() = container.downloads.applyConfig()

    fun openDownloads() { overlay = Overlay.Downloads }

    /** Відкриває готовий файл системним застосунком (лише коли відомий content:// з MediaStore). */
    fun openDownloadedFile(task: com.dmmstudio.dmu.core.DownloadTask) {
        if (task.uri.isEmpty()) return toast(if (task.location.isNotEmpty()) "Файл: ${task.location}" else "Файл недоступний")
        launchExternal(
            Intent(Intent.ACTION_VIEW).setDataAndType(Uri.parse(task.uri), task.mime)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_GRANT_READ_URI_PERMISSION)
        )
    }

    /** Системний список завантажень (файли, збережені цим менеджером, у ньому теж видно). */
    fun openSystemDownloads() {
        launchExternal(Intent(DownloadManager.ACTION_VIEW_DOWNLOADS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }

    // ---------- voice search ----------

    fun voiceSearchAvailable(tab: TabState?): Boolean = tab != null && tab.mode != TabMode.Tor

    /** Uses the system speech recognizer (no RECORD_AUDIO permission needed by the app). */
    fun startVoiceSearch() {
        val tab = selected
        if (!voiceSearchAvailable(tab)) return toast("Голосовий пошук вимкнено в Tor-сесії (аудіо йде до сервісу розпізнавання)")
        val intent = Intent(android.speech.RecognizerIntent.ACTION_RECOGNIZE_SPEECH)
            .putExtra(android.speech.RecognizerIntent.EXTRA_LANGUAGE_MODEL, android.speech.RecognizerIntent.LANGUAGE_MODEL_WEB_SEARCH)
            .putExtra(android.speech.RecognizerIntent.EXTRA_LANGUAGE, java.util.Locale.getDefault().toLanguageTag())
            .putExtra(android.speech.RecognizerIntent.EXTRA_PROMPT, "Скажіть запит")
            .putExtra(android.speech.RecognizerIntent.EXTRA_MAX_RESULTS, 1)
        try {
            launchVoice?.invoke(intent) ?: toast("Голосовий пошук недоступний")
        } catch (_: ActivityNotFoundException) {
            toast("На пристрої немає сервісу розпізнавання мовлення")
        }
    }

    fun onVoiceResult(resultCode: Int, data: Intent?) {
        if (resultCode != Activity.RESULT_OK) return
        val text = data?.getStringArrayListExtra(android.speech.RecognizerIntent.EXTRA_RESULTS)?.firstOrNull()?.trim().orEmpty()
        val tab = selected ?: return
        if (text.isEmpty()) return toast("Нічого не розпізнано")
        navigate(tab, text)
    }

    // ---------- long-press menu ----------

    private fun onLongPress(tab: TabState, wv: WebView): Boolean {
        val hit = wv.hitTestResult
        val extra = hit.extra?.takeIf { ParsedUrl.parse(it)?.isHttp == true } ?: return false
        linkMenu = when (hit.type) {
            WebView.HitTestResult.SRC_ANCHOR_TYPE -> LinkMenu(extra, null, tab.mode)
            WebView.HitTestResult.IMAGE_TYPE -> LinkMenu(null, extra, tab.mode)
            WebView.HitTestResult.SRC_IMAGE_ANCHOR_TYPE -> LinkMenu(null, extra, tab.mode)
            else -> return false
        }
        return true
    }

    /** Opens the link in the neighbouring pane (creating the split with a new tab when needed). */
    fun openLinkInOtherPane(menu: LinkMenu) {
        val url = menu.url ?: return
        val current = selected ?: return
        val otherId = split.otherOf(current.id)
        val other = tabs.firstOrNull { it.id == otherId } ?: openSplitNew() ?: return
        navigate(other, url)
    }

    fun openLinkInNewTab(menu: LinkMenu, background: Boolean) {
        val tab = newTab(menu.mode, select = !background) ?: return
        menu.url?.let { navigate(tab, it) }
    }

    // ---------- reader / translate / find / print / share ----------

    private fun asset(path: String): String = assetCache.getOrPut(path) {
        app.assets.open(path).bufferedReader(Charsets.UTF_8).use { it.readText() }
    }

    private fun isDark(): Boolean = when (settings.themeMode) {
        "dark" -> true
        "light" -> false
        else -> app.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES
    }

    fun toggleReader(tab: TabState) {
        val wv = tab.webView ?: return
        if (tab.readerActive) {
            tab.readerActive = false
            loadInTab(tab, tab.url)
            return
        }
        val script = Translate.fillScript(asset("js/reader_extract.js"), mapOf("MAX_BLOCKS" to Reader.MAX_BLOCKS, "MAX_CHARS" to Reader.MAX_CHARS))
        wv.evaluateJavascript(script) { raw ->
            val json = Json.parseOrNull(raw ?: "null") as? String
            when (val parsed = if (json == null) Reader.ParseResult.NotArticle("Не вдалося прочитати сторінку") else Reader.parseArticle(json)) {
                is Reader.ParseResult.NotArticle -> toast(parsed.message)
                is Reader.ParseResult.Ok -> {
                    val html = Reader.renderHtml(asset("reader.html"), parsed.article, tab.url, isDark(), settings.accentColor)
                    wv.loadDataWithBaseURL("about:blank", html, "text/html", "utf-8", tab.url)
                    tab.readerActive = true
                }
            }
        }
    }

    fun translatePage(tab: TabState) {
        val wv = tab.webView ?: return
        if (tab.translateBusy) return
        tab.translateBusy = true
        val script = Translate.fillScript(asset("js/translate_collect.js"), mapOf("MAX_PAGE_CHARS" to Translate.MAX_PAGE_CHARS))
        wv.evaluateJavascript(script) { raw ->
            val obj = (Json.parseOrNull(raw ?: "null") as? String)?.let(Json::parseOrNull).asObject()
            val texts = obj?.get("texts").asList().orEmpty().map { it.asString() }
            val title = obj?.get("title").asString()
            if (texts.isEmpty()) {
                tab.translateBusy = false
                toast("Немає тексту для перекладу")
                return@evaluateJavascript
            }
            val proxy = if (tab.mode == TabMode.Tor) UrlUtils.parseHostPort(settings.torSocks)?.let { Translator.socksProxy(it.first, it.second) } else null
            viewModelScope.launch {
                val result = Translator.translateAll(texts + title, settings.translateTarget, proxy)
                tab.translateBusy = false
                if (result == null || tab.webView !== wv) {
                    toast("Сервіс перекладу недоступний")
                    return@launch
                }
                val apply = Translate.fillScript(
                    asset("js/translate_apply.js"),
                    mapOf("TRANSLATIONS" to result.dropLast(1), "TITLE" to result.last()),
                )
                wv.evaluateJavascript(apply, null)
                tab.translated = true
                tab.translateOfferFrom = null
            }
        }
    }

    fun showOriginal(tab: TabState) {
        tab.webView?.evaluateJavascript(asset("js/translate_restore.js"), null)
        tab.translated = false
    }

    fun findInPage(text: String) {
        val wv = selected?.webView ?: return
        if (text.isEmpty()) { wv.clearMatches(); findOrdinal = 0; findCount = 0 } else wv.findAllAsync(text)
    }

    fun findNext(forward: Boolean) { selected?.webView?.findNext(forward) }

    fun closeFind() {
        findVisible = false
        selected?.webView?.clearMatches()
    }

    fun print(tab: TabState) {
        val a = activity ?: return
        val wv = tab.webView ?: return
        val name = tab.title.ifBlank { "DMU" }
        (a.getSystemService(Context.PRINT_SERVICE) as PrintManager)
            .print(name, wv.createPrintDocumentAdapter(name), PrintAttributes.Builder().build())
    }

    fun share(tab: TabState) {
        val send = Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, tab.url)
        launchExternal(Intent.createChooser(send, null).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }

    fun toggleDesktop(tab: TabState) {
        tab.desktopSite = !tab.desktopSite
        tab.webView?.let { WebConfig.setDesktopSite(it, tab.desktopSite) }
    }

    fun toggleBookmark(tab: TabState) {
        val url = tab.url
        if (ParsedUrl.parse(url)?.isHttp != true) return
        if (container.bookmarks.contains(url)) container.bookmarks.remove(url) else container.bookmarks.upsert(url, tab.title)
    }

    fun isBookmarked(url: String): Boolean = container.bookmarks.items.value.any { it.url == url }

    fun openExternal(url: String) {
        launchExternal(Intent(Intent.ACTION_VIEW, Uri.parse(url)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }

    private fun launchExternal(intent: Intent) {
        try {
            (activity ?: app).startActivity(intent)
        } catch (_: Exception) {
            toast("Немає застосунку для цієї дії")
        }
    }

    fun toast(text: String) { message = text }

    // ---------- Tor session (Orbot / Tor SOCKS5) ----------

    fun startTorSession() {
        if (torBusy || torActive) return
        if (!policy.allowTor) return toast("Tor заборонено політикою")
        if (!WebConfig.isMultiProfileSupported() || !WebConfig.isProxyOverrideSupported()) {
            return toast("Tor-режим потребує новішого Android System WebView / Chrome")
        }
        val endpoint = UrlUtils.parseHostPort(settings.torSocks) ?: return toast("Некоректна адреса SOCKS у налаштуваннях")
        torBusy = true
        overlay = Overlay.None
        viewModelScope.launch {
            val reachable = kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.IO) {
                try { Socket().use { it.connect(InetSocketAddress(endpoint.first, endpoint.second), 2_000); true } } catch (_: Exception) { false }
            }
            if (!reachable) {
                torBusy = false
                torHelp = true
                return@launch
            }
            tabs.filter { it.mode != TabMode.Tor }.forEach { sleepTab(it) }
            if (!WebConfig.enableProxy(app, endpoint.first, endpoint.second)) {
                torBusy = false
                return@launch toast("Не вдалося увімкнути проксі: Tor-режим скасовано")
            }
            torActive = true
            torBusy = false
            newTab(TabMode.Tor)
        }
    }

    /** Closes every Tor tab, wipes the profile, then removes the proxy (never the other way round). */
    suspend fun endTorSession(thenSelect: TabState?) {
        if (!torActive) return
        tabs.filter { it.mode == TabMode.Tor }.toList().forEach { destroyWebView(it); tabs.remove(it) }
        WebConfig.wipeProfile(TabMode.Tor)
        WebConfig.disableProxy(app)
        torActive = false
        val target = thenSelect ?: tabs.firstOrNull() ?: newTab(TabMode.Normal)
        target?.let { selectTab(it) }
    }

    fun confirmEndTor() {
        val target = pendingSelectAfterTorEnd
        pendingSelectAfterTorEnd = null
        viewModelScope.launch { endTorSession(target) }
    }

    fun openOrbot() {
        val pm = app.packageManager
        val launch = pm.getLaunchIntentForPackage("org.torproject.android")
        launchExternal(
            (launch ?: Intent(Intent.ACTION_VIEW, Uri.parse("https://play.google.com/store/apps/details?id=org.torproject.android")))
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        )
        torHelp = false
    }

    // ---------- data clearing ----------

    fun clearSiteData() {
        WebConfig.clearAllSiteData(settings.profiles, cookies = true, storage = true)
        tabs.forEach { it.webView?.clearCache(true) }
        toast("Cookie, кеш і дані сайтів очищено")
    }

    fun clearHistory() {
        container.history.clear()
        sync.historyCleared()
        toast("Історію очищено")
    }

    /** Called when the activity finishes for good and the policy/user asked to clear data on exit. */
    fun onExit() {
        saveSession()
        if (settings.clearDataOnExit) {
            clearSiteData()
            container.history.clear()
            container.history.flush()
        }
    }


    // ---------- appearance: custom start-page image ----------

    /** Зображення старих версій (один файл); нова бібліотека лежить у [libraryDir]. */
    private val backgroundFile: File get() = File(app.filesDir, "profile/theme_bg.jpg")
    private val libraryDir: File get() = File(app.filesDir, "profile/theme_library")

    /** Імена файлів бібліотеки власних фонів, найновіші першими. */
    fun backgroundLibrary(): List<String> =
        libraryDir.listFiles().orEmpty().map { it.name }.filter(BackgroundFit::isValidName).sortedDescending()

    fun backgroundFile(name: String): File? =
        if (BackgroundFit.isValidName(name)) File(libraryDir, name).takeIf { it.isFile } else null

    /** Файл поточного власного фону: вибраний із бібліотеки, інакше єдине зображення старих версій. */
    fun backgroundImagePath(): String? =
        backgroundFile(settings.backgroundImage)?.path ?: backgroundFile.takeIf { it.isFile }?.path

    /**
     * Додає зображення в бібліотеку. Анімація (GIF / WebP / APNG) зберігається як є (до [BackgroundFit.MAX_ANIMATED_BYTES]),
     * решта перетворюється на JPEG не більше 2048 px; завелика анімація зберігає лише перший кадр.
     */
    fun importBackground(uri: Uri) {
        viewModelScope.launch {
            val result = withContext(Dispatchers.IO) { storeBackground(uri) }
            when {
                result == null -> toast("Не вдалося використати це зображення")
                result == LIBRARY_FULL -> toast("Бібліотека заповнена: видаліть непотрібні зображення")
                else -> {
                    backgroundVersion++
                    updateSettings { it.copy(startBackground = "custom", backgroundImage = result) }
                }
            }
        }
    }

    private fun storeBackground(uri: Uri): String? = try {
        if (backgroundLibrary().size >= BackgroundFit.MAX_LIBRARY_ITEMS) LIBRARY_FULL
        else {
            val resolver = app.contentResolver
            val head = resolver.openInputStream(uri)?.use { input ->
                val out = java.io.ByteArrayOutputStream()
                val buffer = ByteArray(64 * 1024)
                while (out.size() <= BackgroundFit.MAX_ANIMATED_BYTES) {
                    val n = input.read(buffer)
                    if (n < 0) break
                    out.write(buffer, 0, n)
                }
                out.toByteArray()
            }
            val kind = head?.let(BackgroundFit::kind)
            val animated = head != null && head.size <= BackgroundFit.MAX_ANIMATED_BYTES && BackgroundFit.isAnimated(head)
            libraryDir.mkdirs()
            val stamp = System.currentTimeMillis()
            if (animated && kind != null && kind != "jpg") {
                val name = "bg_$stamp.$kind"
                val target = File(libraryDir, name)
                val tmp = File(libraryDir, "$name.tmp")
                tmp.writeBytes(head!!)
                if (tmp.renameTo(target)) name else null
            } else {
                val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
                resolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, bounds) }
                var sample = 1
                while (bounds.outWidth / sample > 2_048 || bounds.outHeight / sample > 2_048) sample *= 2
                val options = BitmapFactory.Options().apply { inSampleSize = sample }
                val bitmap = resolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it, null, options) }
                if (bitmap == null || bitmap.width < 64 || bitmap.height < 64) null
                else saveJpeg(bitmap, "bg_$stamp.jpg")
            }
        }
    } catch (_: Exception) {
        null
    }

    private fun saveJpeg(bitmap: android.graphics.Bitmap, name: String): String? {
        val target = File(libraryDir, name)
        val tmp = File(libraryDir, "$name.tmp")
        libraryDir.mkdirs()
        tmp.outputStream().use { bitmap.compress(android.graphics.Bitmap.CompressFormat.JPEG, 88, it) }
        bitmap.recycle()
        return if (tmp.renameTo(target)) name else null
    }

    fun selectBackground(name: String) {
        if (backgroundFile(name) == null) return
        backgroundVersion++
        updateSettings { it.copy(startBackground = "custom", backgroundImage = name) }
    }

    fun deleteBackground(name: String) {
        backgroundFile(name)?.delete()
        backgroundVersion++
        if (settings.backgroundImage == name) {
            updateSettings { it.copy(backgroundImage = "", startBackground = if (backgroundFile.isFile) "custom" else "none") }
        }
    }

    /** Повертає звичайне (не анімоване) зображення; результат — новий елемент бібліотеки. */
    fun rotateBackground(name: String, degrees: Int) {
        val file = backgroundFile(name) ?: return
        viewModelScope.launch {
            val saved = withContext(Dispatchers.IO) {
                try {
                    if (BackgroundFit.isAnimated(file.readBytes())) null
                    else {
                        val source = BitmapFactory.decodeFile(file.path) ?: return@withContext null
                        val matrix = android.graphics.Matrix().apply { postRotate(degrees.toFloat()) }
                        val rotated = android.graphics.Bitmap.createBitmap(source, 0, 0, source.width, source.height, matrix, true)
                        if (rotated !== source) source.recycle()
                        saveJpeg(rotated, "bg_${System.currentTimeMillis()}.jpg")
                    }
                } catch (_: Exception) {
                    null
                }
            }
            if (saved != null) selectBackground(saved) else toast("Обертання доступне лише для звичайних зображень")
        }
    }

    private companion object { const val LIBRARY_FULL = "#full" }

    fun applyTheme(mode: String, accent: String, background: String) {
        updateSettings { it.copy(themeMode = mode, accentColor = accent, startBackground = background) }
    }

    // ---------- screenshot / save page ----------

    fun takeScreenshot() {
        val tab = selected ?: return
        val wv = tab.webView ?: return toast("Немає сторінки для знімка")
        if (tab.isIsolated) return toast("Знімки в приватних і Tor-вкладках заборонені")
        val a = activity ?: return
        PageTools.capture(a, wv) { bitmap ->
            if (bitmap == null) toast("Не вдалося зробити знімок")
            else viewModelScope.launch {
                val name = "DMU-" + PageTools.stamp() + ".png"
                val (ok, uri) = withContext(Dispatchers.IO) { PageTools.saveImage(app, bitmap, name) }
                if (ok) shot = ShotResult(uri, name) else toast("Не вдалося зберегти знімок")
            }
        }
    }

    fun shareShot(result: ShotResult) {
        val uri = result.uri ?: return
        val send = Intent(Intent.ACTION_SEND).setType("image/png").putExtra(Intent.EXTRA_STREAM, uri)
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        launchExternal(Intent.createChooser(send, "Поділитися знімком").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
    }

    fun savePage() {
        val tab = selected ?: return
        val wv = tab.webView ?: return toast("Немає сторінки для збереження")
        if (!policy.allowDownloads) return toast("Збереження заборонено політикою")
        val title = tab.title
        val url = tab.url
        val tmp = File(app.cacheDir, "page_" + System.currentTimeMillis() + ".mht")
        wv.saveWebArchive(tmp.path, false) { path ->
            if (path == null) toast("Не вдалося зберегти сторінку")
            else viewModelScope.launch {
                val name = PageTools.archiveName(title, url)
                val ok = withContext(Dispatchers.IO) { PageTools.saveArchive(app, File(path), name).also { File(path).delete() } }
                toast(if (ok) "Збережено в «Завантаження»: $name" else "Не вдалося зберегти сторінку")
            }
        }
    }

    // ---------- zoom ----------

    fun setTabZoom(tab: TabState, percent: Int) {
        tab.zoom = percent.coerceIn(50, 300)
        tab.webView?.settings?.textZoom = tab.zoom
    }

    fun resetTabZoom(tab: TabState) {
        tab.zoom = 0
        tab.webView?.settings?.textZoom = settings.textZoom
    }

    // ---------- cookies and site data ----------

    @Suppress("DEPRECATION")
    fun refreshSiteData() {
        val tab = selected ?: return
        val cookies = WebConfig.cookieManager(tab.mode, tab.profile)
        siteCookies = if (ParsedUrl.parse(tab.url)?.isHttp == true) {
            cookies.getCookie(tab.url)?.split(";")?.map { it.trim().substringBefore('=') }?.filter { it.isNotEmpty() }.orEmpty()
        } else emptyList()
        WebConfig.webStorage(tab.mode, tab.profile).getOrigins { map ->
            siteOrigins = map.values.mapNotNull { it as? WebStorage.Origin }
                .map { SiteOrigin(it.origin.orEmpty(), it.usage) }
                .filter { it.origin.isNotEmpty() }
                .sortedByDescending { it.usage }
        }
    }

    fun deleteSiteCookie(name: String) {
        val tab = selected ?: return
        val host = ParsedUrl.parse(tab.url)?.host ?: return
        val cookies = WebConfig.cookieManager(tab.mode, tab.profile)
        val expired = "; Max-Age=0; Expires=Thu, 01 Jan 1970 00:00:00 GMT; Path=/"
        cookies.setCookie(tab.url, "$name=$expired")
        val labels = host.split('.')
        for (i in 0 until labels.size - 1) cookies.setCookie(tab.url, "$name=; Domain=." + labels.drop(i).joinToString(".") + expired)
        cookies.flush()
        refreshSiteData()
    }

    fun deleteSiteCookies() {
        siteCookies.toList().forEach { deleteSiteCookie(it) }
        toast("Cookie цього сайту видалено")
    }

    fun deleteSiteOrigin(origin: String) {
        val tab = selected ?: return
        WebConfig.webStorage(tab.mode, tab.profile).deleteOrigin(origin)
        refreshSiteData()
    }

    fun clearBrowsingData(history: Boolean, historySinceMs: Long, cookies: Boolean, cache: Boolean, siteData: Boolean, permissions: Boolean) {
        if (history) {
            if (historySinceMs <= 0L) { container.history.clear(); sync.historyCleared() }
            else {
                val now = System.currentTimeMillis()
                container.history.mutate { it.removeBetween(now - historySinceMs, now) }
                sync.historyRangeCleared(now - historySinceMs, now)
            }
        }
        if (cookies || siteData) WebConfig.clearAllSiteData(settings.profiles, cookies, siteData)
        if (cache) tabs.forEach { it.webView?.clearCache(true) }
        if (permissions) container.permissions.clear()
        clearDataDialog = false
        refreshSiteData()
        toast("Дані перегляду очищено")
    }

    // ---------- profiles ----------

    fun createProfile(raw: String): Boolean {
        val name = raw.trim()
        return when {
            !WebConfig.isMultiProfileSupported() -> { toast("Профілі потребують новішого WebView"); false }
            !ProfileNames.isValid(name) -> { toast("Лише A–Z, a–z, 0–9, _ та -, до 32 символів"); false }
            name in settings.profiles -> { toast("Такий профіль уже існує"); false }
            settings.profiles.size >= ProfileNames.MAX -> { toast("Максимум профілів: ${ProfileNames.MAX}"); false }
            else -> { updateSettings { it.copy(profiles = it.profiles + name) }; true }
        }
    }

    fun openProfileTab(profile: String) {
        if (profile.isNotEmpty() && !WebConfig.isMultiProfileSupported()) return toast("Профілі потребують новішого WebView")
        if (newTab(TabMode.Normal, profile = profile) != null) overlay = Overlay.None
    }

    fun deleteProfile(profile: String) {
        tabs.filter { it.profile == profile }.toList().forEach { closeTab(it) }
        WebConfig.deleteUserProfile(profile)
        updateSettings { it.copy(profiles = it.profiles - profile) }
        toast("Профіль «$profile» видалено")
    }

    // ---------- password vault ----------

    private var unlockedUntil = 0L
    private var authContinuation: (() -> Unit)? = null
    private var lastSubmit = ""
    private var lastSubmitMs = 0L

    var vaultUnlocked by mutableStateOf(false)
        private set

    /** Runs [then] only after the user confirmed the device credential (valid for two minutes). */
    fun requireUnlock(then: () -> Unit) {
        if (SystemClock.elapsedRealtime() < unlockedUntil) return then()
        val usedBiometric = launchBiometric?.invoke("Паролі DMU") { ok ->
            if (ok) { markUnlocked(); then() } else toast("Підтвердження скасовано")
        } == true
        if (usedBiometric) return
        val keyguard = app.getSystemService(Context.KEYGUARD_SERVICE) as android.app.KeyguardManager
        if (!keyguard.isDeviceSecure) return toast("Налаштуйте блокування екрана (PIN, графічний ключ чи біометрія), щоб користуватися паролями")
        @Suppress("DEPRECATION")
        val intent = keyguard.createConfirmDeviceCredentialIntent("Паролі DMU", "Підтвердіть, що це ви")
            ?: return toast("Автентифікація недоступна")
        authContinuation = then
        launchAuth?.invoke(intent) ?: toast("Автентифікація недоступна")
    }

    fun onAuthResult(resultCode: Int) {
        val next = authContinuation
        authContinuation = null
        if (resultCode == Activity.RESULT_OK) {
            markUnlocked()
            next?.invoke()
        } else toast("Підтвердження скасовано")
    }

    private fun markUnlocked() {
        unlockedUntil = SystemClock.elapsedRealtime() + 120_000
        vaultUnlocked = true
    }

    // ---------- password audit, encrypted export / import ----------

    sealed interface VaultTransfer {
        data object Export : VaultTransfer
        class Import(val text: String) : VaultTransfer
    }

    var vaultTransfer by mutableStateOf<VaultTransfer?>(null)
    private var pendingExport: String? = null

    fun auditReport(items: List<Credential>): AuditReport =
        PasswordAudit.audit(items.map { AuditEntry(it.id, it.host, it.username, it.password, it.timeMillis) }, System.currentTimeMillis())

    fun beginExport() { vaultTransfer = VaultTransfer.Export }

    fun beginImport() { launchImport?.invoke() ?: toast("Імпорт недоступний") }

    /** Encrypts on a background thread (PBKDF2 is deliberately slow), then asks the system for a destination file. */
    fun exportVault(passphrase: String) {
        vaultTransfer = null
        viewModelScope.launch {
            val text = withContext(Dispatchers.Default) {
                try {
                    val items = container.vault.all().map { VaultItem(it.host, it.username, it.password, it.timeMillis) }
                    VaultCrypto.export(items, passphrase, SecureRandom())
                } catch (_: IllegalArgumentException) {
                    null
                }
            }
            if (text == null) return@launch toast("Парольна фраза має містити щонайменше ${VaultCrypto.MIN_PASSPHRASE} символів")
            pendingExport = text
            launchExport?.invoke("dmu-passwords.dmuvault") ?: run { pendingExport = null; toast("Експорт недоступний") }
        }
    }

    fun onExportUri(uri: Uri?) {
        val text = pendingExport
        pendingExport = null
        if (uri == null || text == null) return
        viewModelScope.launch {
            val ok = withContext(Dispatchers.IO) {
                try {
                    app.contentResolver.openOutputStream(uri, "wt")?.use { it.write(text.toByteArray(Charsets.UTF_8)) } != null
                } catch (_: Exception) {
                    false
                }
            }
            toast(if (ok) "Експортовано. Зберігайте файл і парольну фразу окремо" else "Не вдалося записати файл")
        }
    }

    fun onImportUri(uri: Uri?) {
        if (uri == null) return
        viewModelScope.launch {
            val text = withContext(Dispatchers.IO) {
                try {
                    app.contentResolver.openInputStream(uri)?.use { input ->
                        val out = java.io.ByteArrayOutputStream()
                        val buffer = ByteArray(8192)
                        while (true) {
                            val n = input.read(buffer)
                            if (n < 0) break
                            if (out.size() + n > VaultCrypto.MAX_FILE_BYTES) return@use null
                            out.write(buffer, 0, n)
                        }
                        String(out.toByteArray(), Charsets.UTF_8)
                    }
                } catch (_: Exception) {
                    null
                }
            }
            if (text == null) toast("Файл не вдалося прочитати або він завеликий") else vaultTransfer = VaultTransfer.Import(text)
        }
    }

    fun importVault(text: String, passphrase: String) {
        viewModelScope.launch {
            when (val r = withContext(Dispatchers.Default) { VaultCrypto.import(text, passphrase) }) {
                is VaultImport.WrongPassphrase -> toast("Неправильна парольна фраза")
                is VaultImport.Invalid -> { vaultTransfer = null; toast(r.message) }
                is VaultImport.Ok -> {
                    vaultTransfer = null
                    var added = 0
                    r.items.forEach {
                        if (!container.vault.contains(it.host, it.username, it.password)) {
                            container.vault.save(it.host, it.username, it.password)
                            added++
                        }
                    }
                    refreshVault()
                    toast("Імпортовано: $added, пропущено дублікатів: ${r.items.size - added}")
                }
            }
        }
    }

    // ---------- QR ----------

    var qrResult by mutableStateOf<QrContent?>(null)

    fun openQr() { overlay = Overlay.Qr }

    fun onQrScanned(raw: String) { qrResult = QrContent.classify(raw) }

    fun dismissQr() { qrResult = null }

    fun openQrLink(text: String) {
        qrResult = null
        overlay = Overlay.None
        openUrl(text)
    }

    fun copyPlain(text: String) {
        (app.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager).setPrimaryClip(ClipData.newPlainText("dmu", text))
        toast("Скопійовано")
    }

    /** URL that may be encoded as a QR code; Tor and private pages are excluded to avoid leaking them. */
    fun qrSource(tab: TabState?): String? =
        tab?.takeIf { it.mode == TabMode.Normal && ParsedUrl.parse(it.url)?.isHttp == true }?.url

    fun lockVault() {
        unlockedUntil = 0L
        vaultUnlocked = false
        vaultItems = emptyList()
        fillChoices = null
        container.vault.forget()
    }

    fun openPasswords() = requireUnlock {
        refreshVault()
        overlay = Overlay.Passwords
    }

    fun refreshVault() {
        vaultItems = container.vault.all().sortedWith(compareBy({ it.host }, { it.username }))
    }

    fun addCredential(host: String, username: String, password: String): Boolean {
        val h = UrlUtils.normalizeHost(host.trim().removePrefix("https://").removePrefix("http://").substringBefore('/'))
        if (h.isEmpty() || password.isEmpty()) { toast("Потрібні сайт і пароль"); return false }
        container.vault.save(h, username.trim(), password)
        refreshVault()
        return true
    }

    fun deleteCredential(id: Long) {
        container.vault.remove(id)
        refreshVault()
    }

    fun clearVault() {
        container.vault.clear()
        refreshVault()
    }

    fun generatePassword(): String = PasswordVault.generate()

    fun copySecret(text: String) {
        val clipboard = app.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager
        val clip = ClipData.newPlainText("dmu", text)
        if (Build.VERSION.SDK_INT >= 33) {
            clip.description.extras = PersistableBundle().apply { putBoolean(ClipDescription.EXTRA_IS_SENSITIVE, true) }
        }
        clipboard.setPrimaryClip(clip)
        toast("Скопійовано. Буфер очиститься через 30 с")
        viewModelScope.launch {
            delay(30_000)
            val current = clipboard.primaryClip?.takeIf { it.itemCount > 0 }?.getItemAt(0)?.text?.toString()
            if (current == null || current == text) {
                if (Build.VERSION.SDK_INT >= 28) clipboard.clearPrimaryClip() else clipboard.setPrimaryClip(ClipData.newPlainText("", ""))
            }
        }
    }

    /** Only normal, recorded tabs report logins; the page can merely cause a prompt, never a silent save. */
    private fun installLoginBridge(tab: TabState, wv: WebView) {
        if (!tab.isRecorded || !policy.allowPasswordSaving || !settings.offerSavePasswords) return
        if (!WebViewFeature.isFeatureSupported(WebViewFeature.WEB_MESSAGE_LISTENER)) return
        if (!WebViewFeature.isFeatureSupported(WebViewFeature.DOCUMENT_START_SCRIPT)) return
        try {
            WebViewCompat.addWebMessageListener(wv, WebConfig.VAULT_BRIDGE_NAME, setOf("*")) { _, message, sourceOrigin, isMainFrame, _ ->
                if (isMainFrame) onLoginSubmitted(sourceOrigin.toString(), message.data)
            }
            WebViewCompat.addDocumentStartJavaScript(wv, WebConfig.LOGIN_CAPTURE_SCRIPT, setOf("*"))
        } catch (_: Exception) {
            // feature unavailable at runtime: passwords can still be added manually
        }
    }

    private fun onLoginSubmitted(origin: String, data: String?) {
        if (data == null || data.length > 2_048 || savePrompt != null) return
        if (!origin.startsWith("https://")) return
        val o = Json.parseOrNull(data).asObject() ?: return
        val user = o["u"].asString().take(256)
        val pass = o["p"].asString().take(512)
        val host = UrlUtils.normalizeHost(ParsedUrl.parse(origin)?.host ?: return)
        if (pass.isEmpty() || host.isEmpty()) return
        val key = "$host|$user|$pass"
        val now = SystemClock.elapsedRealtime()
        if (key == lastSubmit && now - lastSubmitMs < 5_000) return
        lastSubmit = key
        lastSubmitMs = now
        val vault = container.vault
        val known = vault.contains(host, user, pass)
        val update = !known && vault.all().any { it.host == host && it.username == user }
        if (!vaultUnlocked) vault.forget()
        if (!known) savePrompt = SavePrompt(host, user, pass, update)
    }

    fun confirmSavePassword() {
        val prompt = savePrompt ?: return
        container.vault.save(prompt.host, prompt.username, prompt.password)
        if (!vaultUnlocked) container.vault.forget()
        savePrompt = null
        toast("Пароль збережено")
    }

    fun dismissSavePassword() { savePrompt = null }

    fun fillPassword() {
        val tab = selected ?: return
        val host = UrlUtils.normalizeHost(ParsedUrl.parse(tab.url)?.host ?: return toast("Відкрийте сторінку входу"))
        requireUnlock {
            val items = container.vault.forHost(host)
            when {
                items.isEmpty() -> toast("Для $host немає збережених паролів")
                items.size == 1 -> fillWith(tab, items[0])
                else -> fillChoices = items
            }
        }
    }

    fun fillWith(tab: TabState, credential: Credential) {
        val user = Json.stringify(credential.username)
        val pass = Json.stringify(credential.password)
        val script = """
            (function (u, p) {
              var pw = document.querySelector('input[type=password]');
              if (!pw) return 'nofield';
              function setv(el, v) {
                var d = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value');
                d.set.call(el, v);
                el.dispatchEvent(new Event('input', { bubbles: true }));
                el.dispatchEvent(new Event('change', { bubbles: true }));
              }
              var inputs = (pw.form || document).querySelectorAll('input'), user = null;
              for (var i = 0; i < inputs.length; i++) {
                if (inputs[i] === pw) break;
                var t = (inputs[i].type || 'text').toLowerCase();
                if (t === 'text' || t === 'email' || t === 'tel') user = inputs[i];
              }
              if (user && u) setv(user, u);
              setv(pw, p);
              return 'ok';
            })($user, $pass)
        """.trimIndent()
        tab.webView?.evaluateJavascript(script) { result ->
            if (result?.contains("nofield") == true) toast("На сторінці немає поля пароля")
        }
        fillChoices = null
        container.vault.forget()
    }

    // ---------- AI-асистент ----------

    val aiTurns = androidx.compose.runtime.mutableStateListOf<AiTurn>()
    var aiPage by mutableStateOf<AiPage?>(null)
        private set
    var aiBusy by mutableStateOf(false)
        private set
    var aiNote by mutableStateOf("")
        private set
    var aiHasKey by mutableStateOf(false)
        private set
    private val aiHistory = mutableListOf<AiMessage>()
    private var aiTab: TabState? = null
    private var aiLastMs = 0L

    fun openAssistant(tab: TabState) {
        if (tab.mode == TabMode.Tor) return toast("AI-асистент вимкнено в Tor-вкладках: текст сторінки було б надіслано стороннім сервісам")
        aiHasKey = container.aiKey.has
        if (aiTab?.id != tab.id || aiPage?.url != tab.url) resetAssistant()
        aiTab = tab
        aiNote = ""
        overlay = Overlay.Assistant
    }

    fun closeAssistant() {
        container.ai.cancel()
        aiBusy = false
        overlay = Overlay.None
    }

    fun resetAssistant() {
        container.ai.cancel()
        aiBusy = false
        aiHistory.clear()
        aiTurns.clear()
        aiPage = null
        aiNote = ""
    }

    fun aiGrantConsent(granted: Boolean) = updateSettings { it.copy(aiConsent = granted) }

    fun aiSetModel(id: String) = updateSettings { it.copy(aiModel = AiModels.normalize(id)) }

    fun aiSaveKey(raw: String): Boolean {
        val key = AiKey.normalize(raw)
        if (!AiKey.looksValid(key)) {
            toast("Невірний формат ключа: очікується рядок, що починається з sk-ant-")
            return false
        }
        return try {
            container.aiKey.set(key)
            aiHasKey = true
            true
        } catch (e: Exception) {
            toast("Не вдалося безпечно зберегти ключ")
            false
        }
    }

    fun aiRemoveKey() {
        resetAssistant()
        container.aiKey.clear()
        aiHasKey = false
    }

    fun aiCancel() {
        container.ai.cancel()
        aiBusy = false
    }

    /** Режим [mode] для відкритої сторінки; для [AiMode.Ask] після першої відповіді — продовження діалогу. */
    fun aiRun(mode: AiMode, question: String = "") {
        val tab = aiTab ?: return
        if (aiBusy || !settings.aiConsent) return
        val key = container.aiKey.get() ?: run { aiHasKey = false; return }
        val now = SystemClock.elapsedRealtime()
        if (!AiThrottle.allowed(aiLastMs, now)) return
        aiLastMs = now
        aiNote = ""
        aiBusy = true
        val label = if (mode == AiMode.Ask) question.trim().take(AiPrompts.MAX_QUESTION_CHARS) else mode.label
        if (mode == AiMode.Ask && aiHistory.isNotEmpty()) {
            aiHistory += AiPrompts.followUp(question)
            startAiRequest(label, key)
            return
        }
        collectAiPage(tab) { page ->
            if (page == null || page.text.isBlank()) {
                aiBusy = false
                aiNote = "Не вдалося отримати текст сторінки"
                return@collectAiPage
            }
            aiPage = page
            aiHistory.clear()
            aiTurns.clear()
            aiHistory += AiPrompts.firstMessage(mode, page, question)
            startAiRequest(label, key)
        }
    }

    private fun collectAiPage(tab: TabState, done: (AiPage?) -> Unit) {
        val wv = tab.webView ?: return done(null)
        val script = Translate.fillScript(
            asset("js/ai_collect.js"),
            mapOf("MAX_CHARS" to AiPrompts.MAX_PAGE_CHARS, "MAX_SELECTION" to AiPrompts.MAX_SELECTION_CHARS),
        )
        wv.evaluateJavascript(script) { raw ->
            val obj = (Json.parseOrNull(raw ?: "null") as? String)?.let(Json::parseOrNull).asObject()
            done(obj?.let { AiPage(it["title"].asString().ifBlank { tab.title }, tab.url, it["text"].asString(), it["selection"].asString()) })
        }
    }

    private fun startAiRequest(label: String, key: String) {
        aiTurns += AiTurn(label, "")
        val index = aiTurns.lastIndex
        val body = AiPrompts.requestJson(settings.aiModel, AiPrompts.trimHistory(aiHistory))
        val answer = StringBuilder()
        container.ai.stream(
            key, body,
            onText = { chunk ->
                answer.append(chunk)
                aiTurns[index] = aiTurns[index].copy(answer = answer.toString())
            },
            onFinish = { result ->
                aiBusy = false
                if (result.ok && answer.isNotBlank()) {
                    aiHistory += AiMessage("assistant", answer.toString())
                    if (result.truncated) aiNote = "Відповідь обрізано через ліміт довжини"
                } else {
                    aiTurns[index] = aiTurns[index].copy(failed = true, answer = answer.toString())
                    aiNote = if (result.ok) "Порожня відповідь моделі" else result.message
                    // Непарне «user»-повідомлення прибираємо, щоб повтор не порушив чергування ролей.
                    if (aiHistory.lastOrNull()?.role == "user") aiHistory.removeAt(aiHistory.lastIndex)
                }
            },
        )
    }

    // ---------- Smart Video Player ----------

    var videoBarVisible by mutableStateOf(false)
    var inPip by mutableStateOf(false)
    /** Виставляється перед входом у PiP, бо onPause активності приходить раніше за зміну режиму. */
    var pipRequested = false

    private var isForeground = true
    private var backgroundTab: TabState? = null
    private var idlePolls = 0
    private val mediaHandler = android.os.Handler(android.os.Looper.getMainLooper())

    private val mediaPoll = object : Runnable {
        override fun run() {
            val tab = backgroundTab ?: return
            val wv = tab.webView ?: return stopBackgroundPlayback(pause = false)
            wv.evaluateJavascript(MEDIA_PLAYING_JS) { raw ->
                if (backgroundTab !== tab) return@evaluateJavascript
                idlePolls = if (raw == "true") 0 else idlePolls + 1
                if (idlePolls >= 2) stopBackgroundPlayback(pause = true) else mediaHandler.postDelayed(this, 3_000)
            }
        }
    }

    private fun startBackgroundPlayback(tab: TabState) {
        backgroundTab = tab
        idlePolls = 0
        container.stopBackgroundMedia = { mediaHandler.post { stopBackgroundPlayback(pause = true) } }
        com.dmmstudio.dmu.data.MediaPlaybackService.start(app, tab.title)
        mediaHandler.postDelayed(mediaPoll, 3_000)
    }

    /** [pause] = true: зупинити відтворення й призупинити сторінку (застосунок у фоні). */
    private fun stopBackgroundPlayback(pause: Boolean) {
        val tab = backgroundTab ?: return
        backgroundTab = null
        mediaHandler.removeCallbacks(mediaPoll)
        container.stopBackgroundMedia = null
        com.dmmstudio.dmu.data.MediaPlaybackService.stop(app)
        if (pause && !isForeground) {
            tab.webView?.evaluateJavascript(PAUSE_MEDIA_JS, null)
            tab.webView?.onPause()
        }
    }

    private fun videoCommand(script: String) { selected?.webView?.evaluateJavascript(script, null) }

    fun seekVideo(seconds: Int) = videoCommand("window.__dmuVideo&&window.__dmuVideo.seek($seconds)")

    fun toggleVideoPlayback() = videoCommand("window.__dmuVideo&&window.__dmuVideo.toggle()")

    /** Передає швидкість і режим автоповного екрана всім відкритим сторінкам. */
    fun applyVideoSettings() {
        val s = settings
        val rate = String.format(java.util.Locale.US, "%.2f", s.videoRate / 100f)
        val js = "window.__dmuVideo&&window.__dmuVideo.configure(${s.videoAutoFullscreen},$rate)"
        tabs.forEach { it.webView?.evaluateJavascript(js, null) }
    }

    fun changeVideoRate(delta: Int) {
        updateSettings { it.copy(videoRate = com.dmmstudio.dmu.core.SpeechRate.step(it.videoRate, delta)) }
        applyVideoSettings()
    }

    fun toggleVideoAutoFullscreen() {
        updateSettings { it.copy(videoAutoFullscreen = !it.videoAutoFullscreen) }
        applyVideoSettings()
    }

    fun toggleVideoGestures() = updateSettings { it.copy(videoGestures = !it.videoGestures) }
    fun toggleVideoPip() = updateSettings { it.copy(videoPip = !it.videoPip) }
    fun toggleVideoBackground() = updateSettings { it.copy(videoBackground = !it.videoBackground) }

    // ---------- Text-to-Speech ----------

    val speech get() = container.speech
    private var speechTab: TabState? = null
    private var speechUrl = ""

    fun toggleSpeech(tab: TabState) {
        if (speech.isActive && speechTab === tab) stopSpeech() else startSpeech(tab)
    }

    private fun startSpeech(tab: TabState) {
        val wv = tab.webView ?: return
        if (tab.mode == TabMode.Tor) return toast("Озвучення вимкнено в Tor-вкладках: системний синтезатор може використовувати мережу")
        stopSpeech()
        val script = Translate.fillScript(
            asset("js/tts_collect.js"),
            mapOf("MAX_PARAS" to com.dmmstudio.dmu.core.SpeechPlan.MAX_PARAGRAPHS, "MAX_CHARS" to com.dmmstudio.dmu.core.SpeechPlan.MAX_CHARS),
        )
        ensureNotificationPermission {
            wv.evaluateJavascript(script) { raw ->
                val obj = (Json.parseOrNull(raw ?: "null") as? String)?.let(Json::parseOrNull).asObject()
                val paragraphs = obj?.get("paras").asList().orEmpty().map { it.asString() }
                if (paragraphs.isEmpty()) return@evaluateJavascript toast("На сторінці немає тексту для озвучення")
                speechTab = tab
                speechUrl = tab.url
                speech.onParagraph = { paragraph -> highlightSpeech(paragraph) }
                speech.onEnded = {
                    clearSpeechHighlight()
                    speech.error.takeIf { it.isNotEmpty() }?.let { toast(it) }
                }
                speech.start(obj?.get("title").asString().ifBlank { tab.title }, obj?.get("lang").asString(), paragraphs)
                if (!speech.isActive && speech.error.isNotEmpty()) toast(speech.error)
            }
        }
    }

    fun stopSpeech() = speech.stop()

    private fun highlightSpeech(paragraph: Int) {
        val tab = speechTab ?: return
        val wv = tab.webView
        if (wv == null || tab.url != speechUrl) return stopSpeech()   // сторінка змінилася
        wv.evaluateJavascript("window.__dmuTts&&window.__dmuTts.hl($paragraph)", null)
    }

    private fun clearSpeechHighlight() {
        speechTab?.webView?.evaluateJavascript("window.__dmuTts&&window.__dmuTts.clear()", null)
    }

    fun changeSpeechRate(delta: Int) {
        updateSettings { it.copy(ttsRate = com.dmmstudio.dmu.core.SpeechRate.step(it.ttsRate, delta)) }
        speech.applySettings()
    }

    fun chooseSpeechVoice(name: String) {
        updateSettings { it.copy(ttsVoice = name) }
        speech.applySettings()
    }

    override fun onCleared() {
        stopBackgroundPlayback(pause = false)
        tabs.toList().forEach { destroyWebView(it) }
        super.onCleared()
    }

    // Має стояти в кінці класу: усі властивості (mutableStateOf тощо) мусять бути ініціалізовані до запуску.
    init {
        sweepPermissions()
        restoreOrStart()
        viewModelScope.launch {
            while (true) {
                delay(60_000)
                sleepIdleTabs()
                sweepPermissions()
            }
        }
    }
}

private const val MEDIA_PLAYING_JS =
    "(function(){var m=document.querySelectorAll('video,audio');for(var i=0;i<m.length;i++){if(!m[i].paused&&!m[i].ended&&m[i].readyState>2)return true;}return false;})()"

private const val PAUSE_MEDIA_JS =
    "(function(){document.querySelectorAll('video,audio').forEach(function(m){try{m.pause();}catch(e){}});})()"

private object AtomicFileRead {
    fun text(file: java.io.File): String? = com.dmmstudio.dmu.core.AtomicFile.read(file)
}
