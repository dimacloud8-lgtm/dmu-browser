package com.dmmstudio.dmu.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.browser.Overlay
import com.dmmstudio.dmu.core.UrlUtils
import java.text.DateFormat
import java.util.Date

@Composable
fun OfflineScreen(vm: BrowserViewModel) {
    val current = vm.selected?.takeIf { it.isRecorded }?.url.orEmpty()
    val date = DateFormat.getDateTimeInstance(DateFormat.SHORT, DateFormat.SHORT)
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Офлайн-сторінки", onBack = { vm.overlay = Overlay.None }) {
            TextButton(onClick = { vm.clearOffline() }, enabled = vm.offlineEntries.isNotEmpty()) { Text("Очистити") }
        }
        if (current.isNotEmpty()) Row(Modifier.fillMaxWidth().padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Text("Автозбереження сторінок цього сайту", Modifier.weight(1f))
            Switch(checked = vm.isAutoHost(current), onCheckedChange = { vm.toggleAutoHost(current) })
        }
        LazyColumn(Modifier.fillMaxSize()) {
            if (vm.offlinePending.isNotEmpty()) {
                item { Text("У черзі (було без мережі)", Modifier.padding(12.dp), style = MaterialTheme.typography.labelLarge) }
                items(vm.offlinePending, key = { "p$it" }) { url ->
                    Row(Modifier.fillMaxWidth().clickable { vm.dropPending(url); vm.newTab(com.dmmstudio.dmu.browser.TabMode.Normal, url); vm.overlay = Overlay.None }.padding(12.dp)) {
                        Text(UrlUtils.displayText(url), Modifier.weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis)
                        TextButton(onClick = { vm.dropPending(url) }) { Text("✕") }
                    }
                }
            }
            item {
                Text(
                    if (vm.offlineEntries.isEmpty()) "Збережених сторінок немає" else "Збережені",
                    Modifier.padding(12.dp), style = MaterialTheme.typography.labelLarge,
                )
            }
            items(vm.offlineEntries, key = { it.id }) { e ->
                Row(Modifier.fillMaxWidth().clickable { vm.openOfflineInCurrent(e) }.padding(horizontal = 12.dp, vertical = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text((if (e.auto) "⟳ " else "") + e.title.ifBlank { UrlUtils.displayText(e.url) }, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(
                            UrlUtils.displayText(e.url) + " · " + date.format(Date(e.savedAt)) + " · " + (e.bytes / 1024) + " КБ",
                            maxLines = 1, overflow = TextOverflow.Ellipsis, fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f),
                        )
                    }
                    TextButton(onClick = { vm.deleteOffline(e.id) }) { Text("✕") }
                }
            }
        }
    }
}
