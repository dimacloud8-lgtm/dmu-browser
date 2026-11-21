package com.dmmstudio.dmu.ui

import android.content.Intent
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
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
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.browser.Overlay
import com.dmmstudio.dmu.core.SyncEnvelope
import java.text.DateFormat
import java.util.Date

@Composable
fun SyncScreen(vm: BrowserViewModel) {
    val sync = vm.sync
    val context = LocalContext.current
    var phrase by remember { mutableStateOf("") }
    var confirmOff by remember { mutableStateOf(false) }
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri: Uri? ->
        if (uri != null) {
            runCatching {
                context.contentResolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION)
            }
            sync.setFolder(uri)
        }
    }
    val options = sync.config.options
    val date = DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT)

    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Хмарна синхронізація", onBack = { vm.overlay = Overlay.None })
        if (sync.running) LinearProgressIndicator(Modifier.fillMaxWidth())
        Column(Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            Text(
                "Дані зберігаються в одному зашифрованому файлі «${SyncEnvelope.FILE_NAME}» у папці, яку ви обираєте " +
                    "(Google Drive, OneDrive, Syncthing, мережева папка). Власного сервера немає: шифрування AES-256 на вашому " +
                    "пристрої, ключ виводиться з парольної фрази. Паролі сайтів не синхронізуються (використовуйте експорт сховища).",
                fontSize = 13.sp,
            )

            Text("1. Папка", style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.primary)
            Text(folderLabel(sync.config.folder), fontSize = 13.sp, maxLines = 2, overflow = TextOverflow.Ellipsis)
            OutlinedButton(onClick = { picker.launch(null) }) { Text(if (sync.config.folder.isBlank()) "Обрати папку" else "Змінити папку") }

            Text("2. Парольна фраза", style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.primary)
            Text(
                if (sync.hasPassphrase) "Фразу збережено на цьому пристрої (показати її неможливо). На всіх пристроях вона має бути однаковою."
                else "Мінімум ${SyncEnvelope.MIN_PASSPHRASE} символів. Відновити фразу неможливо: без неї дані з файлу не прочитати.",
                fontSize = 13.sp,
            )
            OutlinedTextField(
                phrase, { phrase = it }, Modifier.fillMaxWidth(), singleLine = true,
                label = { Text(if (sync.hasPassphrase) "Нова фраза (необов'язково)" else "Парольна фраза") },
                visualTransformation = PasswordVisualTransformation(),
            )
            Button(onClick = { if (sync.setPassphrase(phrase)) phrase = "" }, enabled = phrase.isNotBlank()) { Text("Зберегти фразу") }

            HorizontalDivider()
            Text("Що синхронізувати", style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.primary)
            SyncSwitch("Закладки", options.bookmarks) { sync.setOptions(com.dmmstudio.dmu.core.SyncOptions(it, options.history, options.tabs, options.settings)) }
            SyncSwitch("Історія", options.history && !sync.historyBlockedByPolicy, if (sync.historyBlockedByPolicy) "Вимкнено політикою організації" else null, !sync.historyBlockedByPolicy) {
                sync.setOptions(com.dmmstudio.dmu.core.SyncOptions(options.bookmarks, it, options.tabs, options.settings))
            }
            SyncSwitch("Відкриті вкладки", options.tabs, "Лише звичайні вкладки; приватні й Tor не передаються") {
                sync.setOptions(com.dmmstudio.dmu.core.SyncOptions(options.bookmarks, options.history, it, options.settings))
            }
            SyncSwitch("Налаштування браузера", options.settings && !sync.settingsBlockedByPolicy, if (sync.settingsBlockedByPolicy) "Недоступно на керованому пристрої" else "Без секретів, Tor-адреси та згоди AI", !sync.settingsBlockedByPolicy) {
                sync.setOptions(com.dmmstudio.dmu.core.SyncOptions(options.bookmarks, options.history, options.tabs, it))
            }
            SyncSwitch("Автосинхронізація", sync.config.auto, "При вході й виході із застосунку, не частіше ніж раз на ${sync.config.intervalMinutes} хв") {
                sync.update { c -> c.copy(auto = it) }
            }

            HorizontalDivider()
            Button(onClick = { sync.syncNow() }, enabled = sync.ready && !sync.running) { Text("Синхронізувати зараз") }
            if (sync.status.isNotEmpty()) {
                Text(sync.status, fontSize = 13.sp, color = if (sync.statusIsError) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface)
            }
            if (sync.lastSyncMillis > 0) Text("Остання синхронізація: ${date.format(Date(sync.lastSyncMillis))}", fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))

            if (sync.devices.isNotEmpty()) {
                HorizontalDivider()
                Text("Вкладки з інших пристроїв", style = MaterialTheme.typography.titleSmall, color = MaterialTheme.colorScheme.primary)
                sync.devices.forEach { (_, device) ->
                    Text("${device.name} · ${date.format(Date(device.timeMillis))}", fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
                    device.tabs.forEach { tab ->
                        Column(Modifier.fillMaxWidth().clickable { sync.openDeviceTab(tab.url) }.padding(vertical = 4.dp)) {
                            Text(tab.title.ifBlank { tab.url }, maxLines = 1, overflow = TextOverflow.Ellipsis)
                            Text(tab.url, fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.55f))
                        }
                    }
                }
            }

            if (sync.config.folder.isNotBlank() || sync.hasPassphrase) {
                HorizontalDivider()
                if (confirmOff) {
                    Text("Фраза й стан синхронізації на цьому пристрої буде забуто. Файл у папці та локальні дані не змінюються.", fontSize = 13.sp)
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Button(onClick = { sync.disable(); confirmOff = false }) { Text("Вимкнути") }
                        TextButton(onClick = { confirmOff = false }) { Text("Скасувати") }
                    }
                } else TextButton(onClick = { confirmOff = true }) { Text("Вимкнути синхронізацію на цьому пристрої") }
            }
        }
    }
}

@Composable
private fun SyncSwitch(title: String, checked: Boolean, subtitle: String? = null, enabled: Boolean = true, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(title)
            if (subtitle != null) Text(subtitle, fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
        }
        Switch(checked = checked, onCheckedChange = onChange, enabled = enabled)
    }
}

/** Людське ім'я папки з URI дерева документів (останній сегмент ідентифікатора). */
private fun folderLabel(uri: String): String {
    if (uri.isBlank()) return "Папку не обрано"
    val decoded = runCatching { Uri.decode(uri) }.getOrDefault(uri)
    return decoded.substringAfterLast("tree/", decoded).substringAfterLast(':').ifBlank { decoded }
}
