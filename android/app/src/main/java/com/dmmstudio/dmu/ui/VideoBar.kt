package com.dmmstudio.dmu.ui

import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.horizontalScroll
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.core.Settings

/** Панель керування відео на сторінці: перемотування, пауза, швидкість 0.5×–3×, режими. */
@Composable
fun VideoBar(vm: BrowserViewModel, settings: Settings) {
    val mark = { on: Boolean -> if (on) " ✓" else "" }
    Row(
        Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).padding(horizontal = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        TextButton(onClick = { vm.seekVideo(-10) }) { Text("⏪10") }
        TextButton(onClick = { vm.toggleVideoPlayback() }) { Text("⏯") }
        TextButton(onClick = { vm.seekVideo(10) }) { Text("10⏩") }
        TextButton(onClick = { vm.changeVideoRate(-1) }) { Text("−") }
        Text(String.format(java.util.Locale.US, "%.2f×", settings.videoRate / 100f), fontSize = 13.sp)
        TextButton(onClick = { vm.changeVideoRate(1) }) { Text("+") }
        TextButton(onClick = { vm.toggleVideoAutoFullscreen() }) { Text("Авто-повний екран" + mark(settings.videoAutoFullscreen), fontSize = 12.sp) }
        TextButton(onClick = { vm.toggleVideoGestures() }) { Text("Жести" + mark(settings.videoGestures), fontSize = 12.sp) }
        TextButton(onClick = { vm.toggleVideoPip() }) { Text("PiP" + mark(settings.videoPip), fontSize = 12.sp) }
        TextButton(onClick = { vm.toggleVideoBackground() }) { Text("Фон" + mark(settings.videoBackground), fontSize = 12.sp) }
        TextButton(onClick = { vm.videoBarVisible = false }) { Text("✕") }
    }
    HorizontalDivider()
}
