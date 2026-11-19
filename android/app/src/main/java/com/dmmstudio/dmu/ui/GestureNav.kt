package com.dmmstudio.dmu.ui

import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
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
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalViewConfiguration
import androidx.compose.ui.unit.dp
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.browser.Overlay
import com.dmmstudio.dmu.core.GestureAction
import com.dmmstudio.dmu.core.GestureConfig
import com.dmmstudio.dmu.core.GestureKind
import com.dmmstudio.dmu.core.GestureRecognizer

/**
 * Observes pointers in the initial pass without consuming them, so buttons inside keep working.
 * Swipes fire [onGesture] on release; [doubleTap] additionally reports [GestureKind.DoubleTap].
 */
fun Modifier.gestureNav(doubleTap: Boolean, onGesture: (GestureKind) -> Unit): Modifier = pointerInput(doubleTap) {
    val slop = viewConfiguration.touchSlop
    val minSwipe = 64.dp.toPx()
    var lastUp = 0L
    var lastX = 0f
    var lastY = 0f
    awaitEachGesture {
        val down = awaitFirstDown(requireUnconsumed = false, pass = PointerEventPass.Initial)
        var up = down
        do {
            val event = awaitPointerEvent(PointerEventPass.Initial)
            up = event.changes.firstOrNull() ?: break
        } while (event.changes.any { it.pressed })
        val dx = up.position.x - down.position.x
        val dy = up.position.y - down.position.y
        val swipe = GestureRecognizer.swipe(dx, dy, up.uptimeMillis - down.uptimeMillis, minSwipe)
        when {
            swipe != null -> { lastUp = 0L; onGesture(swipe) }
            doubleTap && dx * dx + dy * dy <= slop * slop -> {
                if (lastUp > 0 && GestureRecognizer.isDoubleTap(lastUp, down.uptimeMillis, down.position.x - lastX, down.position.y - lastY, slop * 4f)) {
                    lastUp = 0L
                    onGesture(GestureKind.DoubleTap)
                } else {
                    lastUp = up.uptimeMillis; lastX = down.position.x; lastY = down.position.y
                }
            }
        }
    }
}

private val kindLabels = mapOf(
    GestureKind.SwipeRight to "Свайп вправо", GestureKind.SwipeLeft to "Свайп вліво", GestureKind.SwipeDown to "Свайп вниз",
    GestureKind.SwipeUp to "Свайп вгору", GestureKind.DoubleTap to "Подвійний дотик (смуга під адресою)",
)

private val actionLabels = mapOf(
    GestureAction.None to "Нічого", GestureAction.Back to "Назад", GestureAction.Forward to "Вперед", GestureAction.NewTab to "Нова вкладка",
    GestureAction.CloseTab to "Закрити вкладку", GestureAction.Reload to "Оновити", GestureAction.NextTab to "Наступна вкладка",
    GestureAction.PreviousTab to "Попередня вкладка", GestureAction.Home to "Домашня сторінка", GestureAction.ShowTabs to "Список вкладок",
)

@Composable
fun GesturesScreen(vm: BrowserViewModel) {
    val config = vm.gestureConfig
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Жести", onBack = { vm.overlay = Overlay.None }) {
            TextButton(onClick = { vm.updateGestureConfig(GestureConfig.DEFAULT) }) { Text("Скинути") }
        }
        Row(Modifier.fillMaxWidth().padding(12.dp), verticalAlignment = Alignment.CenterVertically) {
            Text("Жести навігації", Modifier.weight(1f))
            Switch(config.enabled, { vm.updateGestureConfig(config.copy(enabled = it)) })
        }
        Text(
            "Свайпи працюють на нижній панелі та на смузі під адресним рядком, щоб не заважати прокрутці сторінок.",
            Modifier.padding(horizontal = 12.dp), color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.7f),
        )
        GestureKind.entries.forEach { kind ->
            var open by remember { mutableStateOf(false) }
            Row(Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = 4.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.SpaceBetween) {
                Text(kindLabels.getValue(kind), Modifier.weight(1f))
                androidx.compose.foundation.layout.Box {
                    TextButton(onClick = { open = true }, enabled = config.enabled) { Text(actionLabels.getValue(config.bindings.getValue(kind))) }
                    DropdownMenu(open, { open = false }) {
                        GestureAction.entries.forEach { a ->
                            DropdownMenuItem(text = { Text(actionLabels.getValue(a)) }, onClick = { open = false; vm.updateGestureConfig(config.with(kind, a)) })
                        }
                    }
                }
            }
        }
    }
}
