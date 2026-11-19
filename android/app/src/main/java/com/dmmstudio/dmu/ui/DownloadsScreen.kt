package com.dmmstudio.dmu.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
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
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.browser.Overlay
import com.dmmstudio.dmu.core.DownloadConfig
import com.dmmstudio.dmu.core.DownloadFormat
import com.dmmstudio.dmu.core.DownloadState
import com.dmmstudio.dmu.core.DownloadTask
import com.dmmstudio.dmu.core.UrlUtils

private val limitChoices = listOf(0, 128, 256, 512, 1024, 2048, 5120, 10240)

private fun limitLabel(kbps: Int): String = when {
    kbps <= 0 -> "Без обмеження"
    kbps >= 1024 && kbps % 1024 == 0 -> "${kbps / 1024} МБ/с"
    else -> "$kbps КБ/с"
}

private fun statusText(t: DownloadTask): String = when (t.state) {
    DownloadState.Queued -> "У черзі"
    DownloadState.Running -> buildString {
        append(DownloadFormat.size(t.received))
        if (t.total > 0) append(" з ").append(DownloadFormat.size(t.total))
        if (t.speedBps > 0) append(" · ").append(DownloadFormat.size(t.speedBps)).append("/с")
        DownloadFormat.eta(t.etaSeconds).takeIf { it.isNotEmpty() }?.let { append(" · ").append(it) }
    }
    DownloadState.Paused -> "Призупинено · " + DownloadFormat.size(t.received) + if (t.total > 0) " з " + DownloadFormat.size(t.total) else ""
    DownloadState.Completed -> DownloadFormat.size(t.total.takeIf { it > 0 } ?: t.received) + " · " + t.category.label
    DownloadState.Failed -> "Помилка: " + t.error.ifBlank { "невідома" }
    DownloadState.Cancelled -> "Скасовано"
}

@Composable
fun DownloadsScreen(vm: BrowserViewModel) {
    val tasks = vm.downloads
    val settings by vm.settingsFlow.collectAsStateWithLifecycle()
    val cfg = settings.downloadConfig()
    var showOptions by remember { mutableStateOf(false) }
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Завантаження", onBack = { vm.overlay = Overlay.None }) {
            TextButton(onClick = { showOptions = !showOptions }) { Text("Параметри") }
            TextButton(onClick = { vm.clearFinishedDownloads() }, enabled = tasks.any { it.state.isFinished }) { Text("Очистити") }
        }
        if (showOptions) DownloadOptions(vm, cfg)
        LazyColumn(Modifier.fillMaxSize()) {
            if (tasks.isEmpty()) item {
                Text("Завантажень немає", Modifier.padding(16.dp), color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
            }
            items(tasks, key = { it.id }) { task -> DownloadRow(vm, task) }
            item {
                TextButton(onClick = { vm.openSystemDownloads() }, Modifier.padding(8.dp)) { Text("Системний список «Завантаження»") }
            }
        }
    }
}

@Composable
private fun DownloadOptions(vm: BrowserViewModel, cfg: DownloadConfig) {
    Column(Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = 6.dp)) {
        Stepper("Паралельних частин файлу", cfg.parts, 1, DownloadConfig.MAX_PARTS) { v -> vm.updateSettings { it.copy(downloadParts = v) } }
        Stepper("Файлів одночасно", cfg.concurrent, 1, DownloadConfig.MAX_CONCURRENT) { v -> vm.updateSettings { it.copy(downloadConcurrent = v) } }
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text("Ліміт швидкості", Modifier.weight(1f))
            var open by remember { mutableStateOf(false) }
            Box {
                TextButton(onClick = { open = true }) { Text(limitLabel(cfg.limitKbps)) }
                DropdownMenu(open, { open = false }) {
                    limitChoices.forEach { v ->
                        DropdownMenuItem(text = { Text(limitLabel(v)) }, onClick = { open = false; vm.updateSettings { it.copy(downloadLimitKbps = v) }; vm.applyDownloadConfig() })
                    }
                }
            }
        }
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text("Сортувати за типом (папки Images, Video, …)", Modifier.weight(1f))
            Switch(cfg.autoSort, { v -> vm.updateSettings { it.copy(downloadAutoSort = v) } })
        }
        Text(
            "Нові значення діють для наступних завантажень (ліміт швидкості — одразу). Готові файли зберігаються в Download/DMU.",
            fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f),
        )
        HorizontalDivider(Modifier.padding(top = 6.dp))
    }
}

@Composable
private fun Stepper(label: String, value: Int, min: Int, max: Int, onChange: (Int) -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(label, Modifier.weight(1f))
        TextButton(onClick = { onChange((value - 1).coerceAtLeast(min)) }, enabled = value > min) { Text("−") }
        Text(value.toString())
        TextButton(onClick = { onChange((value + 1).coerceAtMost(max)) }, enabled = value < max) { Text("+") }
    }
}

@Composable
private fun DownloadRow(vm: BrowserViewModel, task: DownloadTask) {
    val open = task.state == DownloadState.Completed
    Column(
        Modifier.fillMaxWidth().then(if (open) Modifier.clickable { vm.openDownloadedFile(task) } else Modifier)
            .padding(horizontal = 12.dp, vertical = 8.dp)
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.SpaceBetween) {
            Column(Modifier.weight(1f)) {
                Text(task.fileName, maxLines = 1, overflow = TextOverflow.Ellipsis)
                Text(
                    statusText(task), maxLines = 2, overflow = TextOverflow.Ellipsis, fontSize = 12.sp,
                    color = if (task.state == DownloadState.Failed) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface.copy(alpha = 0.65f),
                )
                if (open && task.location.isNotEmpty())
                    Text(task.location, maxLines = 1, overflow = TextOverflow.Ellipsis, fontSize = 11.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.5f))
                else if (!open) Text(UrlUtils.displayText(task.url), maxLines = 1, overflow = TextOverflow.Ellipsis, fontSize = 11.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.5f))
            }
            when (task.state) {
                DownloadState.Queued, DownloadState.Running -> {
                    TextButton(onClick = { vm.pauseDownload(task.id) }) { Text("⏸") }
                    TextButton(onClick = { vm.cancelDownload(task.id) }) { Text("✕") }
                }
                DownloadState.Paused, DownloadState.Failed -> {
                    TextButton(onClick = { vm.resumeDownload(task.id) }) { Text("▶") }
                    TextButton(onClick = { vm.removeDownload(task.id) }) { Text("✕") }
                }
                else -> TextButton(onClick = { vm.removeDownload(task.id) }) { Text("✕") }
            }
        }
        if (task.state == DownloadState.Running || task.state == DownloadState.Paused || task.state == DownloadState.Queued) {
            val f = task.fraction
            if (f >= 0f) LinearProgressIndicator(progress = { f }, Modifier.fillMaxWidth().padding(top = 4.dp))
            else if (task.state == DownloadState.Running) LinearProgressIndicator(Modifier.fillMaxWidth().padding(top = 4.dp))
        }
    }
    HorizontalDivider()
}
