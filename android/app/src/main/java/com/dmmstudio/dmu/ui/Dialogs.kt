package com.dmmstudio.dmu.ui

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Checkbox
import androidx.compose.material3.OutlinedTextField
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
import androidx.compose.ui.unit.dp
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.browser.DownloadRequest
import com.dmmstudio.dmu.browser.JsDialogRequest
import com.dmmstudio.dmu.browser.LinkMenu
import com.dmmstudio.dmu.browser.PermissionPrompt
import com.dmmstudio.dmu.browser.TabMode

private const val TEMPORARY_GRANT_MS = 3_600_000L

@Composable
fun Dialogs(vm: BrowserViewModel) {
    vm.permissionPrompt?.let { PermissionDialog(it) }
    vm.jsDialog?.let { JsDialog(it) }
    vm.downloadRequest?.let { DangerousDownloadDialog(vm, it) }
    vm.linkMenu?.let { LinkDialog(vm, it) }
    if (vm.torHelp) TorHelpDialog(vm)
    vm.pendingSelectAfterTorEnd?.let { EndTorDialog(vm) }
}

@Composable
private fun PermissionDialog(prompt: PermissionPrompt) {
    var rememberChoice by remember(prompt) { mutableStateOf(false) }
    AlertDialog(
        onDismissRequest = { prompt.resolve(false, false, 0L) },
        title = { Text("Запит дозволу") },
        text = {
            Column {
                Text("${prompt.origin} хоче отримати доступ: ${prompt.permissions.joinToString { it.label }}.")
                if (prompt.canRemember) {
                    Row(Modifier.padding(top = 12.dp), verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(checked = rememberChoice, onCheckedChange = { rememberChoice = it })
                        Text("Запам'ятати відповідь для цього сайту")
                    }
                }
            }
        },
        confirmButton = {
            Row {
                if (prompt.canBeTemporary) TextButton(onClick = { prompt.resolve(true, true, TEMPORARY_GRANT_MS) }) { Text("На 1 год") }
                TextButton(onClick = { prompt.resolve(true, rememberChoice, 0L) }) { Text("Дозволити") }
            }
        },
        dismissButton = { TextButton(onClick = { prompt.resolve(false, rememberChoice, 0L) }) { Text("Заборонити") } },
    )
}

@Composable
private fun JsDialog(request: JsDialogRequest) {
    var text by remember(request) { mutableStateOf(request.defaultValue) }
    AlertDialog(
        onDismissRequest = request.cancel,
        title = { Text(request.origin) },
        text = {
            Column {
                Text(request.message)
                if (request.kind == JsDialogRequest.Kind.Prompt) {
                    OutlinedTextField(text, { text = it }, singleLine = true, modifier = Modifier.padding(top = 8.dp))
                }
            }
        },
        confirmButton = { TextButton(onClick = { request.confirm(text) }) { Text("OK") } },
        dismissButton = {
            if (request.kind != JsDialogRequest.Kind.Alert) {
                TextButton(onClick = request.cancel) { Text("Скасувати") }
            }
        },
    )
}

@Composable
private fun DangerousDownloadDialog(vm: BrowserViewModel, request: DownloadRequest) {
    AlertDialog(
        onDismissRequest = { vm.downloadRequest = null },
        title = { Text("Небезпечний тип файлу") },
        text = { Text("«${request.fileName}» може містити шкідливий код (встановлення програм, скрипти). Завантажуйте лише з довірених джерел.") },
        confirmButton = { TextButton(onClick = { vm.confirmDownload() }) { Text("Завантажити") } },
        dismissButton = { TextButton(onClick = { vm.downloadRequest = null }) { Text("Скасувати") } },
    )
}

@Composable
private fun LinkDialog(vm: BrowserViewModel, menu: LinkMenu) {
    val context = LocalContext.current
    val target = menu.url ?: menu.imageUrl.orEmpty()
    fun close() { vm.linkMenu = null }
    AlertDialog(
        onDismissRequest = ::close,
        title = { Text(target, maxLines = 2) },
        text = {
            Column {
                if (menu.url != null) {
                    TextButton(onClick = { vm.openLinkInNewTab(menu, background = false); close() }) { Text("Відкрити в новій вкладці") }
                    TextButton(onClick = { vm.openLinkInNewTab(menu, background = true); close() }) { Text("Відкрити у фоновій вкладці") }
                    if (menu.mode != TabMode.Tor) TextButton(onClick = { vm.openLinkInOtherPane(menu); close() }) { Text("Відкрити в сусідній панелі") }
                }
                TextButton(onClick = {
                    (context.getSystemService(Context.CLIPBOARD_SERVICE) as ClipboardManager)
                        .setPrimaryClip(ClipData.newPlainText("url", target))
                    close()
                }) { Text("Копіювати адресу") }
                if (menu.imageUrl != null && menu.mode != TabMode.Tor) {
                    TextButton(onClick = {
                        vm.selected?.let { vm.onDownload(it, target, "", null, null) }
                        close()
                    }) { Text("Зберегти зображення") }
                }
            }
        },
        confirmButton = { TextButton(onClick = ::close) { Text("Закрити") } },
    )
}

@Composable
private fun TorHelpDialog(vm: BrowserViewModel) {
    AlertDialog(
        onDismissRequest = { vm.torHelp = false },
        title = { Text("Tor недоступний") },
        text = {
            Text(
                "DMU підключається до SOCKS5-проксі Tor (${vm.settings.torSocks}). Встановіть і запустіть Orbot, " +
                    "натисніть «Start», а потім повторіть. Адресу проксі можна змінити в налаштуваннях."
            )
        },
        confirmButton = { TextButton(onClick = { vm.openOrbot() }) { Text("Відкрити Orbot") } },
        dismissButton = { TextButton(onClick = { vm.torHelp = false }) { Text("Скасувати") } },
    )
}

@Composable
private fun EndTorDialog(vm: BrowserViewModel) {
    AlertDialog(
        onDismissRequest = { vm.pendingSelectAfterTorEnd = null },
        title = { Text("Завершити Tor-сесію?") },
        text = { Text("Tor-вкладки буде закрито, їхні дані видалено. Звичайні вкладки не використовують Tor.") },
        confirmButton = { TextButton(onClick = { vm.confirmEndTor() }) { Text("Завершити") } },
        dismissButton = { TextButton(onClick = { vm.pendingSelectAfterTorEnd = null }) { Text("Лишитись у Tor") } },
    )
}
