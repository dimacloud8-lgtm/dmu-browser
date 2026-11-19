package com.dmmstudio.dmu.ui

import android.view.ViewGroup
import android.widget.FrameLayout
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.getValue
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.browser.TabState
import com.dmmstudio.dmu.core.SplitOrientation

/** Two tabs shown together; touching a pane focuses it, the divider resizes, the strip swaps/rotates/closes. */
@Composable
fun SplitHost(vm: BrowserViewModel) {
    val primary = vm.tabs.firstOrNull { it.id == vm.split.primaryId } ?: return
    val secondary = vm.tabs.firstOrNull { it.id == vm.split.secondaryId } ?: return
    val layout = vm.split
    val horizontal = layout.orientation == SplitOrientation.SideBySide
    var sizePx by remember { mutableIntStateOf(1) }

    Column(Modifier.fillMaxSize()) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            TextButton(onClick = vm::swapSplit) { Text("⇄ Поміняти") }
            TextButton(onClick = vm::toggleSplitOrientation) { Text(if (horizontal) "⬍ Вертикально" else "⬌ Горизонтально") }
            Box(Modifier.weight(1f))
            TextButton(onClick = vm::closeSplit) { Text("Закрити") }
        }
        Box(Modifier.weight(1f).fillMaxWidth().onSizeChanged { sizePx = (if (horizontal) it.width else it.height).coerceAtLeast(1) }) {
            val divider = 10.dp
            @Composable
            fun pane(tab: TabState, modifier: Modifier) {
                Box(
                    modifier
                        .border(if (tab.id == vm.selectedId) 2.dp else 0.dp, MaterialTheme.colorScheme.primary)
                        .pointerInput(tab.id) {
                            awaitPointerEventScope {
                                while (true) {
                                    val e = awaitPointerEvent(PointerEventPass.Initial)
                                    if (e.changes.any { it.pressed } && vm.selectedId != tab.id) vm.selectTab(tab)
                                }
                            }
                        },
                ) { SplitWebView(vm, tab) }
            }
            val handle = Modifier.background(MaterialTheme.colorScheme.outline).pointerInput(horizontal, sizePx) {
                detectDragGestures { change, drag ->
                    change.consume()
                    vm.setSplitRatio(vm.split.ratio + (if (horizontal) drag.x else drag.y) / sizePx)
                }
            }
            if (horizontal) Row(Modifier.fillMaxSize()) {
                pane(primary, Modifier.weight(layout.ratio).fillMaxHeight())
                Box(handle.width(divider).fillMaxHeight())
                pane(secondary, Modifier.weight(1f - layout.ratio).fillMaxHeight())
            } else Column(Modifier.fillMaxSize()) {
                pane(primary, Modifier.weight(layout.ratio).fillMaxWidth())
                Box(handle.height(divider).fillMaxWidth())
                pane(secondary, Modifier.weight(1f - layout.ratio).fillMaxWidth())
            }
        }
    }
}

@Composable
private fun SplitWebView(vm: BrowserViewModel, tab: TabState) {
    val version = tab.webViewVersion
    LaunchedEffect(tab.id, version, tab.sleeping) { if (tab.webView == null) vm.ensureWebView(tab) }
    key(tab.id) {
        AndroidView(
            factory = { ctx -> FrameLayout(ctx) },
            update = { frame ->
                frame.tag = version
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
