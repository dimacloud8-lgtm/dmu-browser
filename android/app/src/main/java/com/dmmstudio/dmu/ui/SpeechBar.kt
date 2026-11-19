package com.dmmstudio.dmu.ui

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.core.Settings
import com.dmmstudio.dmu.data.SpeechEngine

/** Панель керування озвученням: абзац назад/вперед, пауза, стоп, швидкість, голос. */
@Composable
fun SpeechBar(vm: BrowserViewModel, settings: Settings) {
    val speech = vm.speech
    Row(
        Modifier.fillMaxWidth().padding(horizontal = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        TextButton(onClick = { speech.previous() }) { Text("⏮") }
        TextButton(onClick = { speech.toggle() }, enabled = speech.mode != SpeechEngine.Mode.Loading) {
            Text(if (speech.mode == SpeechEngine.Mode.Playing) "⏸" else "▶")
        }
        TextButton(onClick = { speech.next() }) { Text("⏭") }
        TextButton(onClick = { vm.stopSpeech() }) { Text("⏹") }
        TextButton(onClick = { vm.changeSpeechRate(-1) }) { Text("−") }
        Text(String.format(java.util.Locale.US, "%.2f×", settings.ttsRate / 100f), fontSize = 13.sp)
        TextButton(onClick = { vm.changeSpeechRate(1) }) { Text("+") }
        var open by remember { mutableStateOf(false) }
        Box {
            TextButton(onClick = { open = true }) { Text("Голос") }
            DropdownMenu(open, { open = false }) {
                val voices = remember(open) { if (open) speech.voices() else emptyList() }
                if (voices.isEmpty()) DropdownMenuItem(text = { Text("Немає локальних голосів") }, enabled = false, onClick = {})
                DropdownMenuItem(text = { Text("Автоматично") }, onClick = { open = false; vm.chooseSpeechVoice("") })
                voices.forEach { v ->
                    DropdownMenuItem(
                        text = { Text(v.name + " (" + v.locale.toLanguageTag() + ")" + if (v.name == settings.ttsVoice) " ✓" else "") },
                        onClick = { open = false; vm.chooseSpeechVoice(v.name) },
                    )
                }
            }
        }
    }
    Text(
        "Фрагмент ${speech.index + 1} з ${speech.count}" + if (speech.mode == SpeechEngine.Mode.Loading) " · завантаження…" else "",
        Modifier.padding(start = 12.dp, bottom = 2.dp), fontSize = 11.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f),
    )
    HorizontalDivider()
}
