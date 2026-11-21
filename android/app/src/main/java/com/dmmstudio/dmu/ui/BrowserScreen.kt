package com.dmmstudio.dmu.ui

import android.app.Activity
import android.view.ViewGroup
import android.widget.FrameLayout
import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.systemBarsPadding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Button
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.browser.Overlay
import com.dmmstudio.dmu.browser.TabMode
import com.dmmstudio.dmu.browser.TabState
import com.dmmstudio.dmu.core.Backgrounds
import com.dmmstudio.dmu.core.Settings
import com.dmmstudio.dmu.core.Translate
import com.dmmstudio.dmu.core.UrlUtils
import kotlinx.coroutines.delay

@Composable
fun BrowserApp(vm: BrowserViewModel, settings: Settings) {
    val activity = LocalContext.current as Activity
    val fullscreen = vm.customView
    val lastBackMs = remember { androidx.compose.runtime.mutableLongStateOf(0L) }

    // System bars follow the video's fullscreen state.
    LaunchedEffect(fullscreen != null) {
        val controller = WindowCompat.getInsetsController(activity.window, activity.window.decorView)
        if (fullscreen != null) {
            controller.hide(WindowInsetsCompat.Type.systemBars())
            controller.systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        } else controller.show(WindowInsetsCompat.Type.systemBars())
    }

    BackHandler {
        val tab = vm.selected
        when {
            vm.customView != null -> vm.exitFullscreen()
            vm.overlay != Overlay.None -> vm.overlay = Overlay.None
            vm.findVisible -> vm.closeFind()
            tab != null && vm.goBack(tab) -> Unit
            tab != null && vm.tabs.count { it.mode == tab.mode } > 1 -> vm.closeTab(tab)
            else -> {
                // Last page of the last tab: require a second press so Back never exits by accident.
                val now = android.os.SystemClock.elapsedRealtime()
                if (now - lastBackMs.longValue < 2_000) activity.moveTaskToBack(true)
                else {
                    lastBackMs.longValue = now
                    vm.toast("Натисніть «Назад» ще раз для виходу")
                }
            }
        }
    }

    if (fullscreen != null) {
        AndroidView(
            factory = { ctx ->
                VideoGestureLayout(ctx, onSeek = { seconds -> vm.seekVideo(seconds) }, onPip = { enterPictureInPicture(activity, vm) }).apply {
                    (fullscreen.parent as? ViewGroup)?.removeView(fullscreen)
                    addView(fullscreen, 0, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
                }
            },
            update = {
                it.gesturesEnabled = settings.videoGestures
                it.pipVisible = settings.videoPip && !vm.inPip
            },
            modifier = Modifier.fillMaxSize(),
        )
        return
    }

    Surface(Modifier.fillMaxSize().systemBarsPadding().imePadding(), color = MaterialTheme.colorScheme.background) {
        when (vm.overlay) {
            Overlay.Tabs -> TabSwitcher(vm)
            Overlay.History -> LibraryScreen(vm, bookmarks = false)
            Overlay.Bookmarks -> LibraryScreen(vm, bookmarks = true)
            Overlay.Settings -> SettingsScreen(vm, settings)
            Overlay.Permissions -> PermissionsScreen(vm)
            Overlay.About -> AboutScreen(vm)
            Overlay.Appearance -> AppearanceScreen(vm, settings)
            Overlay.SiteData -> SiteDataScreen(vm)
            Overlay.Profiles -> ProfilesScreen(vm, settings)
            Overlay.Passwords -> PasswordsScreen(vm, settings)
            Overlay.Privacy -> PrivacyDashboardScreen(vm)
            Overlay.Qr -> QrScreen(vm)
            Overlay.Workspaces -> WorkspacesScreen(vm)
            Overlay.Offline -> OfflineScreen(vm)
            Overlay.Gestures -> GesturesScreen(vm)
            Overlay.Downloads -> DownloadsScreen(vm)
            Overlay.Assistant -> AssistantScreen(vm, settings)
            Overlay.Sync -> SyncScreen(vm)
            else -> BrowserChrome(vm, settings)
        }
    }
    DialogHost(vm)
}

@Composable
private fun BrowserChrome(vm: BrowserViewModel, settings: Settings) {
    val tab = vm.selected ?: return
    Column(Modifier.fillMaxSize()) {
        TopBar(vm, tab)
        if (tab.loading) {
            LinearProgressIndicator(progress = { tab.progress / 100f }, modifier = Modifier.fillMaxWidth().height(2.dp))
        } else Box(Modifier.height(2.dp))
        // Thin strip below the address bar: swipes and double tap (the page itself keeps its own scrolling).
        Box(Modifier.fillMaxWidth().height(10.dp).gestureNav(doubleTap = true, onGesture = vm::performGesture))

        if (vm.findVisible) FindBar(vm)
        TranslateBar(vm, tab, settings)
        if (vm.speech.isActive) SpeechBar(vm, settings)
        if (vm.videoBarVisible) VideoBar(vm, settings)

        Box(Modifier.weight(1f).fillMaxWidth()) {
            when {
                tab.crashed -> CrashedPage(vm, tab)
                tab.isStartPage -> StartPage(vm, tab, settings)
                vm.splitVisible -> SplitHost(vm)
                else -> WebHost(vm, tab)
            }
        }
        HorizontalDivider()
        BottomBar(vm, tab)
    }
}

@Composable
private fun WebHost(vm: BrowserViewModel, tab: TabState) {
    val version = tab.webViewVersion
    LaunchedEffect(tab.id, version, tab.sleeping) { if (tab.webView == null) vm.ensureWebView(tab) }
    key(tab.id) {
        AndroidView(
            factory = { ctx -> FrameLayout(ctx) },
            update = { frame ->
                frame.tag = version // reading the state re-runs this block when the WebView is swapped
                val wv = tab.webView
                if (wv == null) frame.removeAllViews()
                else if (frame.childCount != 1 || frame.getChildAt(0) !== wv) {
                    frame.removeAllViews()
                    (wv.parent as? ViewGroup)?.removeView(wv)
                    frame.addView(wv, ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT)
                }
            },
            modifier = Modifier.fillMaxSize(),
        )
    }
}

@Composable
private fun TopBar(vm: BrowserViewModel, tab: TabState) {
    Row(Modifier.fillMaxWidth().padding(horizontal = 8.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        AddressBar(vm, tab, Modifier.weight(1f))
        val badge = when (tab.mode) {
            TabMode.Tor -> "TOR"
            TabMode.Private -> "ПРИВ."
            TabMode.Normal -> null
        }
        if (badge != null) {
            Text(
                badge, Modifier.padding(start = 6.dp).clip(RoundedCornerShape(6.dp)).background(MaterialTheme.colorScheme.primary)
                    .padding(horizontal = 6.dp, vertical = 3.dp),
                color = Color.White, fontSize = 11.sp,
            )
        }
    }
}

@Composable
private fun AddressBar(vm: BrowserViewModel, tab: TabState, modifier: Modifier) {
    val focusManager = LocalFocusManager.current
    var focused by remember { mutableStateOf(false) }
    var value by remember(tab.id) { mutableStateOf(TextFieldValue(UrlUtils.displayText(tab.url))) }
    LaunchedEffect(tab.url, focused) { if (!focused) value = TextFieldValue(UrlUtils.displayText(tab.url)) }

    val level = UrlUtils.securityLevel(tab.url)
    val (glyph, glyphColor) = when (level) {
        UrlUtils.SecurityLevel.Secure -> "🔒" to MaterialTheme.colorScheme.onSurface
        UrlUtils.SecurityLevel.Local -> "⌂" to MaterialTheme.colorScheme.onSurface
        UrlUtils.SecurityLevel.NotSecure -> "⚠" to Color(0xFFD93025)
        UrlUtils.SecurityLevel.Internal -> "" to MaterialTheme.colorScheme.onSurface
    }
    Row(
        modifier.clip(RoundedCornerShape(22.dp)).background(MaterialTheme.colorScheme.surfaceVariant).padding(horizontal = 14.dp, vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (glyph.isNotEmpty() && !focused) Text(glyph, color = glyphColor, fontSize = 14.sp, modifier = Modifier.padding(end = 8.dp))
        BasicTextField(
            value = value,
            onValueChange = { value = it },
            singleLine = true,
            textStyle = MaterialTheme.typography.bodyMedium.copy(color = MaterialTheme.colorScheme.onSurface),
            cursorBrush = SolidColor(MaterialTheme.colorScheme.primary),
            keyboardOptions = KeyboardOptions(imeAction = ImeAction.Go, keyboardType = KeyboardType.Uri),
            keyboardActions = KeyboardActions(onGo = {
                vm.navigate(tab, value.text)
                focusManager.clearFocus()
            }),
            modifier = Modifier.weight(1f).onFocusChanged {
                focused = it.isFocused
                if (it.isFocused) value = value.copy(selection = TextRange(0, value.text.length))
            },
            decorationBox = { inner ->
                if (value.text.isEmpty() && !focused) {
                    Text("Пошук або адреса", color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.5f), style = MaterialTheme.typography.bodyMedium)
                }
                inner()
            },
        )
        if (!focused && vm.voiceSearchAvailable(tab)) {
            Text("🎤", fontSize = 18.sp, modifier = Modifier.padding(start = 10.dp).clickable { vm.startVoiceSearch() })
        }
        if (tab.blockedRequests > 0 && !focused) {
            Text("🛡${tab.blockedRequests}", fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.7f), modifier = Modifier.padding(start = 8.dp))
        }
    }
}

@Composable
private fun BottomBar(vm: BrowserViewModel, tab: TabState) {
    var menu by remember { mutableStateOf(false) }
    Row(Modifier.fillMaxWidth().gestureNav(doubleTap = false, onGesture = vm::performGesture).padding(vertical = 2.dp), horizontalArrangement = Arrangement.SpaceEvenly, verticalAlignment = Alignment.CenterVertically) {
        BarButton("‹", !tab.isStartPage, dim = !tab.canGoBack) { vm.goBack(tab) }
        BarButton("›", !tab.isStartPage, dim = !tab.canGoForward) { vm.goForward(tab) }
        BarButton(if (tab.loading) "✕" else "⟳", !tab.isStartPage) { vm.reload(tab) }
        BarButton(vm.tabs.count { it.mode == tab.mode }.toString(), true) { vm.overlay = Overlay.Tabs }
        Box {
            BarButton("⋮", true) { menu = true }
            ChromeMenu(vm, tab, menu) { menu = false }
        }
    }
}

@Composable
private fun BarButton(label: String, enabled: Boolean, dim: Boolean = false, onClick: () -> Unit) {
    TextButton(onClick = onClick, enabled = enabled) {
        Text(label, fontSize = 22.sp, color = LocalContentColor.current.copy(alpha = if (dim) 0.4f else 1f))
    }
}

@Composable
private fun ChromeMenu(vm: BrowserViewModel, tab: TabState, expanded: Boolean, dismiss: () -> Unit) {
    val bookmarked = vm.bookmarks.items.collectAsState().value.any { it.url == tab.url }
    val hasPage = !tab.isStartPage && tab.webView != null
    fun item(text: String, enabled: Boolean = true, action: () -> Unit) = Triple(text, enabled, action)

    val entries = buildList {
        add(item("Нова вкладка") { vm.newTab(if (vm.torActive) TabMode.Tor else TabMode.Normal) })
        add(item("Нова приватна вкладка", vm.policy.allowPrivateTabs && !vm.torActive) { vm.newTab(TabMode.Private) })
        add(item(if (vm.torActive) "Tor-сесія активна" else "Tor-сесія (Orbot)", vm.policy.allowTor && !vm.torActive) { vm.startTorSession() })
        add(item(if (bookmarked) "Видалити закладку" else "Додати закладку", hasPage && tab.mode == TabMode.Normal) { vm.toggleBookmark(tab) })
        add(item("Закладки") { vm.overlay = Overlay.Bookmarks })
        add(item("Історія", vm.policy.allowHistory) { vm.overlay = Overlay.History })
        add(item("Завантаження", vm.policy.allowDownloads) { vm.openDownloads() })
        add(item("Пошук на сторінці", hasPage) { vm.findVisible = true })
        add(item("AI-асистент", hasPage && tab.mode != TabMode.Tor) { vm.openAssistant(tab) })
        add(item(if (vm.speech.isActive) "Зупинити озвучення" else "Озвучити сторінку", hasPage && tab.mode != TabMode.Tor) { vm.toggleSpeech(tab) })
        add(item(if (vm.videoBarVisible) "Сховати панель відео" else "Панель відео", hasPage) { vm.videoBarVisible = !vm.videoBarVisible })
        add(item(if (tab.readerActive) "Вийти з режиму читання" else "Режим читання", hasPage) { vm.toggleReader(tab) })
        add(item(if (tab.translated) "Показати оригінал" else "Перекласти (${vm.settings.translateTarget})", hasPage) {
            if (tab.translated) vm.showOriginal(tab) else vm.translatePage(tab)
        })
        add(item(if (tab.desktopSite) "Мобільна версія сайту" else "Версія для ПК", hasPage) { vm.toggleDesktop(tab) })
        add(item("Масштаб сторінки", hasPage) { vm.zoomDialog = true })
        add(item("Друк / PDF", hasPage) { vm.print(tab) })
        add(item("Знімок екрана", hasPage && !tab.isIsolated) { vm.takeScreenshot() })
        add(item("Зберегти сторінку", hasPage && !tab.isIsolated) { vm.savePage() })
        add(item("Зберегти офлайн", hasPage && tab.isRecorded) { vm.saveOffline(tab) })
        add(item("Офлайн-сторінки") { vm.overlay = Overlay.Offline })
        add(item("Жести") { vm.overlay = Overlay.Gestures })
        add(item(if (vm.split.active) "Закрити розділений екран" else "Розділити екран", tab.mode != TabMode.Tor) { vm.toggleSplit() })
        add(item("Поділитися", hasPage && tab.mode != TabMode.Tor) { vm.share(tab) })
        add(item("Заповнити пароль", hasPage && tab.mode == TabMode.Normal && vm.policy.allowPasswordSaving) { vm.fillPassword() })
        add(item("Паролі", tab.mode == TabMode.Normal && vm.policy.allowPasswordSaving) { vm.openPasswords() })
        add(item("Профілі", vm.policy.allowPrivateTabs) { vm.overlay = Overlay.Profiles })
        add(item("Панель приватності") { vm.overlay = Overlay.Privacy })
        add(item("QR-код") { vm.openQr() })
        add(item("Робочі простори") { vm.overlay = Overlay.Workspaces })
        add(item("Хмарна синхронізація") { vm.overlay = Overlay.Sync })
        add(item("Дозволи сайтів") { vm.overlay = Overlay.Permissions })
        add(item("Cookie та дані сайтів") { vm.overlay = Overlay.SiteData })
        add(item("Очистити дані…") { vm.clearDataDialog = true })
        add(item("Оформлення") { vm.overlay = Overlay.Appearance })
        add(item("Налаштування") { vm.overlay = Overlay.Settings })
        add(item("Про програму") { vm.overlay = Overlay.About })
    }
    DropdownMenu(expanded = expanded, onDismissRequest = dismiss) {
        entries.forEach { (text, enabled, action) ->
            DropdownMenuItem(text = { Text(text) }, enabled = enabled, onClick = { dismiss(); action() })
        }
    }
}

@Composable
private fun FindBar(vm: BrowserViewModel) {
    var query by remember { mutableStateOf("") }
    Row(Modifier.fillMaxWidth().padding(horizontal = 8.dp), verticalAlignment = Alignment.CenterVertically) {
        BasicTextField(
            value = query,
            onValueChange = { query = it; vm.findInPage(it) },
            singleLine = true,
            textStyle = MaterialTheme.typography.bodyMedium.copy(color = MaterialTheme.colorScheme.onSurface),
            cursorBrush = SolidColor(MaterialTheme.colorScheme.primary),
            modifier = Modifier.weight(1f).clip(RoundedCornerShape(8.dp)).background(MaterialTheme.colorScheme.surfaceVariant).padding(10.dp),
        )
        Text(if (vm.findCount == 0) "0" else "${vm.findOrdinal + 1}/${vm.findCount}", Modifier.padding(horizontal = 8.dp), fontSize = 12.sp)
        TextButton(onClick = { vm.findNext(false) }) { Text("↑") }
        TextButton(onClick = { vm.findNext(true) }) { Text("↓") }
        TextButton(onClick = { vm.closeFind() }) { Text("✕") }
    }
}

@Composable
private fun TranslateBar(vm: BrowserViewModel, tab: TabState, settings: Settings) {
    val from = tab.translateOfferFrom
    if (from == null && !tab.translated) return
    Row(
        Modifier.fillMaxWidth().background(MaterialTheme.colorScheme.surfaceVariant).padding(horizontal = 12.dp, vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        val text = when {
            tab.translateBusy -> "Переклад…"
            tab.translated -> "Перекладено: ${Translate.languageName(settings.translateTarget)}"
            else -> "Мова сторінки: $from. Перекласти?"
        }
        Text(text, Modifier.weight(1f), fontSize = 13.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
        if (tab.translated) TextButton(onClick = { vm.showOriginal(tab) }) { Text("Оригінал") }
        else if (!tab.translateBusy) {
            TextButton(onClick = { vm.translatePage(tab) }) { Text("Перекласти") }
            TextButton(onClick = { tab.translateOfferFrom = null }) { Text("✕") }
        }
    }
}

@Composable
private fun CrashedPage(vm: BrowserViewModel, tab: TabState) {
    Column(Modifier.fillMaxSize().padding(24.dp), verticalArrangement = Arrangement.Center, horizontalAlignment = Alignment.CenterHorizontally) {
        Text("Вкладка припинила роботу", style = MaterialTheme.typography.titleMedium)
        Text("Недостатньо пам'яті або збій рушія.", Modifier.padding(vertical = 8.dp), fontSize = 14.sp)
        Button(onClick = { tab.crashed = false; vm.ensureWebView(tab) }) { Text("Відкрити знову") }
    }
}

@Composable
private fun StartPage(vm: BrowserViewModel, tab: TabState, settings: Settings) {
    val bookmarks = vm.bookmarks.items.collectAsState().value.take(8)
    val themed = backgroundAvailable(vm, settings)
    val light = settings.startBackground in Backgrounds.lightIds
    val logoArt = themed && settings.startBackground in logoBackgrounds
    // Over artwork the page colours must not depend on the system theme.
    val textColor = when {
        !themed -> MaterialTheme.colorScheme.onSurface
        light -> Color(0xFF14161A)
        else -> Color.White
    }
    val fieldColor = when {
        !themed -> MaterialTheme.colorScheme.surfaceVariant
        light -> Color.White.copy(alpha = 0.82f)
        else -> Color.Black.copy(alpha = 0.45f)
    }
    val accent = if (themed && !light) Color.White else MaterialTheme.colorScheme.primary
    ThemedBackground(vm, settings, Modifier.fillMaxSize()) {
        Column(Modifier.fillMaxSize().padding(20.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            if (logoArt) Spacer(Modifier.fillMaxHeight(0.36f)) // the artwork carries the logo
            else {
                Box(Modifier.height(48.dp))
                Text("DMU", fontSize = 44.sp, color = if (themed) textColor else MaterialTheme.colorScheme.primary)
            }
            val note = when {
                vm.policyError != null -> "Політику організації пошкоджено: перегляд вимкнено.\n${vm.policyError}"
                tab.mode == TabMode.Tor -> "Tor-сесія: увесь трафік вкладок іде через SOCKS-проксі Tor. Це не Tor Browser: захисту від fingerprinting немає."
                tab.mode == TabMode.Private -> "Приватна вкладка: історія, cookie й кеш не зберігаються."
                else -> "Приватність за замовчуванням: HTTPS-only, блокування трекерів."
            }
            var query by remember(tab.id) { mutableStateOf("") }
            val focusManager = LocalFocusManager.current
            Row(
                Modifier.fillMaxWidth().padding(top = 20.dp).clip(RoundedCornerShape(26.dp)).background(fieldColor)
                    .padding(horizontal = 18.dp, vertical = 14.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                BasicTextField(
                    value = query,
                    onValueChange = { query = it },
                    singleLine = true,
                    textStyle = MaterialTheme.typography.bodyLarge.copy(color = textColor),
                    cursorBrush = SolidColor(accent),
                    keyboardOptions = KeyboardOptions(imeAction = ImeAction.Go, keyboardType = KeyboardType.Uri),
                    keyboardActions = KeyboardActions(onGo = {
                        if (query.isNotBlank()) vm.navigate(tab, query)
                        focusManager.clearFocus()
                    }),
                    modifier = Modifier.weight(1f),
                    decorationBox = { inner ->
                        Box(contentAlignment = Alignment.CenterStart) {
                            if (query.isEmpty()) Text("Пошук або адреса", color = textColor.copy(alpha = 0.6f))
                            inner()
                        }
                    },
                )
                if (vm.voiceSearchAvailable(tab)) Text("🎤", fontSize = 22.sp, modifier = Modifier.padding(start = 10.dp).clickable { vm.startVoiceSearch() })
            }
            Text(note, Modifier.padding(vertical = 16.dp), fontSize = 13.sp, color = textColor.copy(alpha = 0.75f))
            if (tab.mode == TabMode.Normal) {
                bookmarks.forEach { b ->
                    Row(Modifier.fillMaxWidth().clickable { vm.navigate(tab, b.url) }.padding(vertical = 10.dp)) {
                        Text(b.title.ifBlank { b.url }, maxLines = 1, overflow = TextOverflow.Ellipsis, color = textColor)
                    }
                }
            }
        }
    }
}

@Composable
private fun DialogHost(vm: BrowserViewModel) {
    vm.message?.let { text ->
        LaunchedEffect(text) {
            delay(3_000)
            if (vm.message == text) vm.message = null
        }
        Box(Modifier.fillMaxSize().systemBarsPadding().padding(bottom = 80.dp), contentAlignment = Alignment.BottomCenter) {
            Surface(shape = RoundedCornerShape(10.dp), color = MaterialTheme.colorScheme.inverseSurface) {
                Text(text, Modifier.padding(horizontal = 16.dp, vertical = 10.dp), color = MaterialTheme.colorScheme.inverseOnSurface, fontSize = 14.sp)
            }
        }
    }
    Dialogs(vm)
    FeatureDialogs(vm)
}
