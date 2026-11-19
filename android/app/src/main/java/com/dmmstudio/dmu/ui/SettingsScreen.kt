package com.dmmstudio.dmu.ui

import android.app.Activity
import android.app.role.RoleManager
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.provider.Settings as AndroidSettings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Slider
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.dmmstudio.dmu.BuildConfig
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.browser.Overlay
import com.dmmstudio.dmu.core.HostFilter
import com.dmmstudio.dmu.core.Settings
import com.dmmstudio.dmu.core.Translate
import com.dmmstudio.dmu.core.UrlUtils

private val searchPresets = listOf(
    "Google (Україна)" to UrlUtils.DEFAULT_SEARCH_TEMPLATE,
    "DuckDuckGo" to "https://duckduckgo.com/?q={query}",
    "Bing" to "https://www.bing.com/search?q={query}",
    "Brave Search" to "https://search.brave.com/search?q={query}",
)

private val accents = listOf("#2f6df6", "#0b8043", "#c2185b", "#e8710a", "#7b1fa2", "#00838f", "#5f6368", "#d93025")

@Composable
private fun Section(title: String) {
    Text(title, Modifier.padding(start = 16.dp, top = 20.dp, bottom = 4.dp), color = MaterialTheme.colorScheme.primary, style = MaterialTheme.typography.titleSmall)
}

@Composable
private fun SwitchRow(title: String, checked: Boolean, subtitle: String? = null, locked: Boolean = false, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(title)
            val note = listOfNotNull(subtitle, if (locked) "Керується політикою організації" else null).joinToString(". ")
            if (note.isNotEmpty()) Text(note, fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
        }
        Switch(checked = checked, onCheckedChange = onChange, enabled = !locked)
    }
}

@Composable
fun SettingsScreen(vm: BrowserViewModel, s: Settings) {
    val context = LocalContext.current
    val policy = vm.policy
    var homepage by remember(s.homepage) { mutableStateOf(s.homepage) }
    var torSocks by remember(s.torSocks) { mutableStateOf(s.torSocks) }
    var langMenu by remember { mutableStateOf(false) }
    var filterInfo by remember { mutableStateOf<String?>(null) }

    val importLauncher = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        if (uri == null) return@rememberLauncherForActivityResult
        filterInfo = try {
            val bytes = context.contentResolver.openInputStream(uri)?.use { input ->
                val out = java.io.ByteArrayOutputStream()
                val buffer = ByteArray(8192)
                while (true) {
                    val n = input.read(buffer)
                    if (n < 0) break
                    if (out.size() + n > HostFilter.MAX_BYTES) return@use null
                    out.write(buffer, 0, n)
                }
                out.toByteArray()
            }
            if (bytes == null) "Файл перевищує ліміт 2 МБ."
            else vm.importFilter(String(bytes, Charsets.UTF_8), merge = true) ?: "Список імпортовано. Доменів у блокувальнику: ${vm.filter.hostCount}"
        } catch (e: Exception) {
            "Не вдалося прочитати файл."
        }
    }

    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Налаштування", onBack = { vm.overlay = Overlay.None })
        Column(Modifier.weight(1f).fillMaxWidth().verticalScroll(rememberScrollState())) {
            Section("Приватність і безпека")
            SwitchRow("Лише HTTPS", s.httpsOnly, "http автоматично замінюється на https", policy.httpsOnly != null) { v -> vm.updateSettings { it.copy(httpsOnly = v) } }
            SwitchRow("Сигнал GPC / DNT", s.sendGpc, "Sec-GPC і DNT для сайтів") { v -> vm.updateSettings { it.copy(sendGpc = v) } }
            SwitchRow("Блокувати трекери й рекламу", s.blockTrackers, "Доменів у списку: ${vm.filter.hostCount}") { v -> vm.updateSettings { it.copy(blockTrackers = v) } }
            SwitchRow("Блокувати сторонні cookie", s.blockThirdPartyCookies) { v -> vm.updateSettings { it.copy(blockThirdPartyCookies = v) } }
            SwitchRow("Захист від fingerprinting", s.fingerprintProtection, "Шум у canvas/audio/WebGL, узагальнені параметри пристрою. Діє для нових вкладок") { v -> vm.updateSettings { it.copy(fingerprintProtection = v) } }
            SwitchRow("Наближена геолокація", s.approximateLocation, "Сайти бачать координати з точністю ~1,5 км. Діє для нових вкладок") { v -> vm.updateSettings { it.copy(approximateLocation = v) } }
            Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("Автоскидання дозволів")
                    Text(if (s.permissionAutoRevokeDays == 0) "Вимкнено" else "Дозволи без використання ${s.permissionAutoRevokeDays} дн. скасовуються", fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
                }
                listOf(0, 30, 90).forEach { d ->
                    TextButton(onClick = { vm.updateSettings { it.copy(permissionAutoRevokeDays = d) } }) {
                        Text(if (d == 0) "Вимк" else "$d", fontWeight = if (s.permissionAutoRevokeDays == d) androidx.compose.ui.text.font.FontWeight.Bold else null)
                    }
                }
            }
            SwitchRow("Безпечний перегляд Google", s.safeBrowsing, "Перевірка фішингу та шкідливих сайтів") { v -> vm.updateSettings { it.copy(safeBrowsing = v) } }
            SwitchRow("Очищати дані при виході", s.clearDataOnExit, null, policy.clearDataOnExit != null) { v -> vm.updateSettings { it.copy(clearDataOnExit = v) } }
            Row(Modifier.padding(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Button(onClick = { vm.clearSiteData() }) { Text("Очистити cookie та кеш") }
                TextButton(onClick = { vm.clearHistory() }, enabled = policy.allowHistory) { Text("Очистити історію") }
            }
            TextButton(onClick = { vm.overlay = Overlay.Permissions }, modifier = Modifier.padding(horizontal = 8.dp)) { Text("Дозволи сайтів…") }

            Section("Блокувальник: власні списки")
            Text("Формати: hosts, список доменів, правила Adblock «||домен^».", Modifier.padding(horizontal = 16.dp), fontSize = 12.sp)
            TextButton(onClick = { importLauncher.launch(arrayOf("text/*", "application/octet-stream")) }, enabled = policy.allowFilterImport, modifier = Modifier.padding(horizontal = 8.dp)) {
                Text("Імпортувати список…")
            }
            filterInfo?.let { Text(it, Modifier.padding(horizontal = 16.dp), fontSize = 12.sp) }

            Section("Пошук і сторінки")
            val engineLocked = policy.searchEngine != null
            searchPresets.forEach { (name, template) ->
                Row(Modifier.fillMaxWidth().padding(horizontal = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                    androidx.compose.material3.RadioButton(selected = s.searchEngine == template, enabled = !engineLocked, onClick = { vm.updateSettings { it.copy(searchEngine = template) } })
                    Text(name)
                }
            }
            if (engineLocked) Text("Пошук керується політикою організації", Modifier.padding(horizontal = 16.dp), fontSize = 12.sp)
            OutlinedTextField(
                value = homepage, onValueChange = { homepage = it }, singleLine = true, enabled = policy.homepage == null,
                label = { Text("Домашня сторінка (порожньо — стартова)") },
                modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 4.dp),
            )
            TextButton(onClick = {
                val value = homepage.trim()
                if (value.isEmpty() || com.dmmstudio.dmu.core.ParsedUrl.parse(value)?.isHttp == true) vm.updateSettings { it.copy(homepage = value) }
                else vm.toast("Потрібна адреса http(s)")
            }, enabled = policy.homepage == null, modifier = Modifier.padding(horizontal = 8.dp)) { Text("Зберегти домашню сторінку") }

            Section("Переклад")
            SwitchRow("Пропонувати переклад", s.translateOffer) { v -> vm.updateSettings { it.copy(translateOffer = v) } }
            Row(Modifier.padding(horizontal = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                Text("Перекладати на:", Modifier.padding(start = 8.dp))
                TextButton(onClick = { langMenu = true }) { Text(Translate.languageName(s.translateTarget)) }
                DropdownMenu(expanded = langMenu, onDismissRequest = { langMenu = false }) {
                    Translate.languages.forEach { lang ->
                        DropdownMenuItem(text = { Text(lang.name) }, onClick = { langMenu = false; vm.updateSettings { it.copy(translateTarget = lang.code) } })
                    }
                }
            }
            Text("Текст сторінки надсилається до Google Translate.", Modifier.padding(horizontal = 16.dp), fontSize = 12.sp)

            Section("Швидкість і пам'ять")
            SwitchRow("Сплячі вкладки", s.sleepingTabs, "Фонові вкладки вивантажуються з пам'яті через ${s.sleepAfterMinutes} хв") { v -> vm.updateSettings { it.copy(sleepingTabs = v) } }
            Slider(
                value = s.sleepAfterMinutes.toFloat(), onValueChange = { v -> vm.updateSettings { it.copy(sleepAfterMinutes = v.toInt().coerceIn(1, 240)) } },
                valueRange = 1f..60f, enabled = s.sleepingTabs, modifier = Modifier.padding(horizontal = 16.dp),
            )
            SwitchRow("Відновлювати вкладки", s.restoreSession) { v -> vm.updateSettings { it.copy(restoreSession = v) } }

            Section("Вигляд")
            Row(Modifier.padding(horizontal = 8.dp)) {
                listOf("system" to "Системна", "light" to "Світла", "dark" to "Темна").forEach { (mode, label) ->
                    TextButton(onClick = { vm.updateSettings { it.copy(themeMode = mode) } }) {
                        Text(label, color = if (s.themeMode == mode) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface)
                    }
                }
            }
            Row(Modifier.padding(horizontal = 16.dp, vertical = 4.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                accents.forEach { hex -> ColorDot(parseAccent(hex), s.accentColor.equals(hex, true)) { vm.updateSettings { it.copy(accentColor = hex) } } }
            }
            Text("Масштаб тексту: ${s.textZoom}%", Modifier.padding(start = 16.dp, top = 8.dp))
            Slider(
                value = s.textZoom.toFloat(), onValueChange = { v -> vm.updateSettings { it.copy(textZoom = (v / 10).toInt() * 10) } },
                valueRange = 50f..200f, modifier = Modifier.padding(horizontal = 16.dp),
            )

            Section("Tor")
            Text("Tor-сесія працює через SOCKS5-проксі (Orbot). Це не Tor Browser: захисту від fingerprinting немає.", Modifier.padding(horizontal = 16.dp), fontSize = 12.sp)
            OutlinedTextField(
                value = torSocks, onValueChange = { torSocks = it }, singleLine = true,
                label = { Text("SOCKS5 (хост:порт)") }, isError = UrlUtils.parseHostPort(torSocks) == null,
                modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 4.dp),
            )
            TextButton(onClick = {
                if (UrlUtils.parseHostPort(torSocks) != null) vm.updateSettings { it.copy(torSocks = torSocks.trim()) } else vm.toast("Некоректна адреса")
            }, modifier = Modifier.padding(horizontal = 8.dp)) { Text("Зберегти адресу SOCKS") }

            Section("Вигляд")
            TextButton(onClick = { vm.overlay = Overlay.Appearance }, modifier = Modifier.padding(horizontal = 8.dp)) { Text("Теми, фони й анімація…") }

            Section("Система")
            TextButton(onClick = { requestDefaultBrowser(context as Activity) }, modifier = Modifier.padding(horizontal = 8.dp)) { Text("Зробити браузером за замовчуванням") }
            if (vm.policyRepo().isManaged) Text("Застосовано політику організації.", Modifier.padding(horizontal = 16.dp), fontSize = 12.sp)
            HorizontalDivider(Modifier.padding(top = 12.dp))
            Text("DMU Browser ${BuildConfig.VERSION_NAME} · Мартинів Д. · DMM_Studio Pro · Львів 2026", Modifier.padding(16.dp), fontSize = 12.sp)
            TextButton(onClick = { vm.overlay = Overlay.About }, modifier = Modifier.padding(horizontal = 8.dp)) { Text("Про програму") }
        }
    }
}

private fun requestDefaultBrowser(activity: Activity) {
    try {
        if (Build.VERSION.SDK_INT >= 29) {
            val roles = activity.getSystemService(RoleManager::class.java)
            if (roles.isRoleAvailable(RoleManager.ROLE_BROWSER) && !roles.isRoleHeld(RoleManager.ROLE_BROWSER)) {
                @Suppress("DEPRECATION")
                activity.startActivityForResult(roles.createRequestRoleIntent(RoleManager.ROLE_BROWSER), 1001)
                return
            }
        }
        activity.startActivity(Intent(AndroidSettings.ACTION_MANAGE_DEFAULT_APPS_SETTINGS))
    } catch (_: Exception) {
        // settings screen unavailable on this device
    }
}
