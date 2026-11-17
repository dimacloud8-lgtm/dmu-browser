package com.dmmstudio.dmu.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.material3.Button
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.dmmstudio.dmu.BuildConfig
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.browser.Overlay
import com.dmmstudio.dmu.browser.SitePermission
import com.dmmstudio.dmu.browser.TabMode
import com.dmmstudio.dmu.core.UrlUtils

@Composable
fun ScreenHeader(title: String, onBack: () -> Unit, actions: @Composable () -> Unit = {}) {
    Row(Modifier.fillMaxWidth().padding(horizontal = 4.dp, vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        TextButton(onClick = onBack) { Text("‹", fontSize = 26.sp) }
        Text(title, Modifier.weight(1f), style = MaterialTheme.typography.titleLarge)
        actions()
    }
    HorizontalDivider()
}

@Composable
fun TabSwitcher(vm: BrowserViewModel) {
    var group by remember { mutableStateOf(vm.selected?.mode ?: TabMode.Normal) }
    val visible = vm.tabs.filter { it.mode == group }
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Вкладки", onBack = { vm.overlay = Overlay.None }) {
            TextButton(onClick = { vm.closeAll(group) }, enabled = visible.isNotEmpty()) { Text("Закрити всі") }
        }
        Row(Modifier.fillMaxWidth().padding(8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            listOf(TabMode.Normal to "Звичайні", TabMode.Private to "Приватні", TabMode.Tor to "Tor").forEach { (mode, label) ->
                val active = group == mode
                Text(
                    label,
                    Modifier.weight(1f).clip(RoundedCornerShape(18.dp))
                        .background(if (active) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.surfaceVariant)
                        .clickable { group = mode }.padding(vertical = 10.dp),
                    color = if (active) androidx.compose.ui.graphics.Color.White else MaterialTheme.colorScheme.onSurface,
                    textAlign = androidx.compose.ui.text.style.TextAlign.Center,
                )
            }
        }
        LazyColumn(Modifier.weight(1f).fillMaxWidth()) {
            items(visible, key = { it.id }) { tab ->
                val selected = tab.id == vm.selectedId
                Row(
                    Modifier.fillMaxWidth().padding(horizontal = 8.dp, vertical = 4.dp).clip(RoundedCornerShape(12.dp))
                        .background(if (selected) MaterialTheme.colorScheme.surfaceVariant else MaterialTheme.colorScheme.surface)
                        .clickable { vm.selectTab(tab); if (vm.selectedId == tab.id) vm.overlay = Overlay.None }
                        .padding(12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Column(Modifier.weight(1f)) {
                        Text(
                            (if (tab.sleeping) "💤 " else "") + tab.title.ifBlank { UrlUtils.displayText(tab.url).ifBlank { "Нова вкладка" } },
                            maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.bodyLarge,
                        )
                        Text(UrlUtils.displayText(tab.url), maxLines = 1, overflow = TextOverflow.Ellipsis, fontSize = 12.sp,
                            color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
                    }
                    TextButton(onClick = { vm.closeTab(tab) }) { Text("✕") }
                }
            }
        }
        Button(
            onClick = {
                when (group) {
                    TabMode.Tor -> if (vm.torActive) { vm.newTab(TabMode.Tor); vm.overlay = Overlay.None } else vm.startTorSession()
                    else -> if (vm.newTab(group) != null) vm.overlay = Overlay.None
                }
            },
            modifier = Modifier.fillMaxWidth().padding(12.dp),
        ) { Text(if (group == TabMode.Tor && !vm.torActive) "Почати Tor-сесію" else "Нова вкладка") }
    }
}

@Composable
fun LibraryScreen(vm: BrowserViewModel, bookmarks: Boolean) {
    val repo = if (bookmarks) vm.bookmarks else vm.history
    val items by repo.items.collectAsState()
    var query by remember { mutableStateOf("") }
    val words = query.lowercase().split(' ').filter { it.isNotEmpty() }
    val shown = if (words.isEmpty()) items else items.filter { r -> words.all { it in (r.url + " " + r.title).lowercase() } }

    Column(Modifier.fillMaxSize()) {
        ScreenHeader(if (bookmarks) "Закладки" else "Історія", onBack = { vm.overlay = Overlay.None }) {
            if (!bookmarks) TextButton(onClick = { vm.clearHistory() }, enabled = items.isNotEmpty()) { Text("Очистити") }
        }
        BasicTextField(
            value = query, onValueChange = { query = it }, singleLine = true,
            textStyle = MaterialTheme.typography.bodyMedium.copy(color = MaterialTheme.colorScheme.onSurface),
            cursorBrush = SolidColor(MaterialTheme.colorScheme.primary),
            modifier = Modifier.fillMaxWidth().padding(8.dp).clip(RoundedCornerShape(10.dp)).background(MaterialTheme.colorScheme.surfaceVariant).padding(12.dp),
            decorationBox = { inner ->
                if (query.isEmpty()) Text("Пошук", color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.5f))
                inner()
            },
        )
        if (shown.isEmpty()) {
            Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) { Text("Порожньо") }
        } else LazyColumn(Modifier.fillMaxSize()) {
            items(shown, key = { it.url }) { record ->
                Row(
                    Modifier.fillMaxWidth().clickable {
                        val tab = vm.selected
                        vm.overlay = Overlay.None
                        if (tab != null) vm.navigate(tab, record.url)
                    }.padding(horizontal = 16.dp, vertical = 8.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Column(Modifier.weight(1f)) {
                        Text(record.title.ifBlank { record.url }, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(UrlUtils.displayText(record.url), maxLines = 1, overflow = TextOverflow.Ellipsis, fontSize = 12.sp,
                            color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
                    }
                    TextButton(onClick = { repo.remove(record.url) }) { Text("✕") }
                }
            }
        }
    }
}

@Composable
fun PermissionsScreen(vm: BrowserViewModel) {
    val rules by vm.permissionRules.items.collectAsState()
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Дозволи сайтів", onBack = { vm.overlay = Overlay.None }) {
            TextButton(onClick = { vm.permissionRules.clear() }, enabled = rules.isNotEmpty()) { Text("Скинути всі") }
        }
        if (rules.isEmpty()) {
            Box(Modifier.fillMaxSize(), contentAlignment = Alignment.Center) { Text("Збережених дозволів немає") }
        } else LazyColumn(Modifier.fillMaxSize()) {
            rules.forEach { (origin, perms) ->
                item(key = origin) {
                    Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)) {
                        Text(origin, style = MaterialTheme.typography.titleSmall)
                        perms.forEach { (key, allowed) ->
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                Text(
                                    "${SitePermission.fromKey(key)?.label ?: key}: ${if (allowed) "дозволено" else "заборонено"}",
                                    Modifier.weight(1f), fontSize = 14.sp,
                                )
                                TextButton(onClick = { vm.permissionRules.revoke(origin, key) }) { Text("Скасувати") }
                            }
                        }
                    }
                    HorizontalDivider()
                }
            }
        }
    }
}

@Composable
fun ColorDot(color: androidx.compose.ui.graphics.Color, selected: Boolean, onClick: () -> Unit) {
    Box(
        Modifier.size(32.dp).clip(CircleShape).background(color).clickable(onClick = onClick)
            .then(if (selected) Modifier.padding(2.dp).background(androidx.compose.ui.graphics.Color.White.copy(alpha = 0.35f), CircleShape) else Modifier),
    )
}

@Composable
fun AboutScreen(vm: BrowserViewModel) {
    val rows = listOf(
        "Версія" to BuildConfig.VERSION_NAME,
        "Автор" to "Мартинів Д.",
        "Студія" to "DMM_Studio Pro",
        "Місце" to "Україна, Львів",
        "Рік" to "2026",
        "Рушій" to "Android System WebView (Chromium)",
    )
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Про програму", onBack = { vm.overlay = Overlay.None }) {}
        Column(Modifier.fillMaxWidth().padding(24.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            Text("DMU Browser", fontSize = 30.sp, color = MaterialTheme.colorScheme.primary)
            Text("Приватний браузер для Android", Modifier.padding(top = 4.dp, bottom = 20.dp), fontSize = 14.sp)
            rows.forEach { (label, value) ->
                Row(Modifier.fillMaxWidth().padding(vertical = 6.dp)) {
                    Text(label, Modifier.weight(0.35f), fontSize = 14.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
                    Text(value, Modifier.weight(0.65f), fontSize = 14.sp)
                }
                HorizontalDivider()
            }
            Text("© 2026 Мартинів Д., DMM_Studio Pro, Львів", Modifier.padding(top = 20.dp), fontSize = 12.sp)
        }
    }
}
