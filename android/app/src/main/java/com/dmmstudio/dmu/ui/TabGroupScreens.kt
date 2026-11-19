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
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.MaterialTheme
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
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.browser.Overlay
import com.dmmstudio.dmu.browser.TabState
import com.dmmstudio.dmu.core.TabGroup
import com.dmmstudio.dmu.core.TabGroups
import com.dmmstudio.dmu.core.UrlUtils

/** Colour labels shared by groups and workspaces; index = stored colour value. */
val LabelColors: List<Color> = listOf(
    Color(0xFF1A73E8), Color(0xFFD93025), Color(0xFF188038), Color(0xFFF9AB00),
    Color(0xFF9334E6), Color(0xFFE8710A), Color(0xFF12B5CB), Color(0xFF5F6368),
)

fun labelColor(index: Int): Color = LabelColors[index.mod(LabelColors.size)]

@Composable
private fun ColorDot(index: Int, size: Int = 14, selected: Boolean = false, onClick: (() -> Unit)? = null) {
    val base = Modifier.size(size.dp).clip(CircleShape).background(labelColor(index))
    Box(if (onClick != null) base.clickable(onClick = onClick) else base) {
        if (selected) Text("✓", Modifier.align(Alignment.Center), color = Color.White, fontSize = (size / 1.6).sp)
    }
}

/** Header of a group section in the tab switcher. */
@Composable
fun GroupHeader(vm: BrowserViewModel, group: TabGroup?) {
    var menu by remember { mutableStateOf(false) }
    var edit by remember { mutableStateOf(false) }
    Row(Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
        if (group != null) { ColorDot(group.color); Text("  ") }
        Text(
            group?.let { it.name + if (it.category.isNotEmpty()) " · ${it.category}" else "" } ?: "Без групи",
            Modifier.weight(1f), style = MaterialTheme.typography.labelLarge, maxLines = 1, overflow = TextOverflow.Ellipsis,
        )
        if (group != null) Box {
            TextButton(onClick = { menu = true }) { Text("⋯") }
            DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                DropdownMenuItem(text = { Text("Змінити") }, onClick = { menu = false; edit = true })
                DropdownMenuItem(text = { Text("Розгрупувати") }, onClick = { menu = false; vm.deleteGroup(group.id) })
                DropdownMenuItem(text = { Text("Закрити групу") }, onClick = { menu = false; vm.closeGroupTabs(group.id) })
            }
        }
    }
    if (edit && group != null) GroupDialog(
        title = "Група вкладок", initial = group, categories = vm.groupList.map { it.category }.filter { it.isNotEmpty() }.distinct(),
        onDismiss = { edit = false },
    ) { name, color, category -> vm.updateGroup(group.id, name, color, category); edit = false }
}

@Composable
fun GroupDialog(
    title: String, initial: TabGroup?, categories: List<String>, onDismiss: () -> Unit,
    onConfirm: (name: String, color: Int, category: String) -> Unit,
) {
    var name by remember { mutableStateOf(initial?.name ?: "") }
    var category by remember { mutableStateOf(initial?.category ?: "") }
    var color by remember { mutableStateOf(initial?.color ?: 0) }
    AlertDialog(
        onDismissRequest = onDismiss, title = { Text(title) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(name, { name = it.take(TabGroups.MAX_NAME) }, label = { Text("Назва") }, singleLine = true)
                OutlinedTextField(category, { category = it.take(TabGroups.MAX_CATEGORY) }, label = { Text("Категорія (необов’язково)") }, singleLine = true)
                if (categories.isNotEmpty()) Text("Наявні: " + categories.joinToString(", "), fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    LabelColors.indices.forEach { i -> ColorDot(i, 28, i == color) { color = i } }
                }
            }
        },
        confirmButton = { TextButton(onClick = { onConfirm(name, color, category) }, enabled = name.isNotBlank()) { Text("Готово") } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Скасувати") } },
    )
}

/** One tab line in the switcher with the "assign to group" menu (normal tabs only). */
@Composable
fun TabSwitcherRow(vm: BrowserViewModel, tab: TabState, groupable: Boolean) {
    val selected = tab.id == vm.selectedId
    var menu by remember { mutableStateOf(false) }
    var newGroup by remember { mutableStateOf(false) }
    Row(
        Modifier.fillMaxWidth().padding(horizontal = 8.dp, vertical = 4.dp).clip(RoundedCornerShape(12.dp))
            .background(if (selected) MaterialTheme.colorScheme.surfaceVariant else MaterialTheme.colorScheme.surface)
            .clickable { vm.selectTab(tab); if (vm.selectedId == tab.id) vm.overlay = Overlay.None }
            .padding(12.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        vm.groupOf(tab)?.let { ColorDot(it.color, 10); Text("  ") }
        Column(Modifier.weight(1f)) {
            Text(
                (if (tab.sleeping) "💤 " else "") + tab.title.ifBlank { UrlUtils.displayText(tab.url).ifBlank { "Нова вкладка" } },
                maxLines = 1, overflow = TextOverflow.Ellipsis, style = MaterialTheme.typography.bodyLarge,
            )
            Text(UrlUtils.displayText(tab.url), maxLines = 1, overflow = TextOverflow.Ellipsis, fontSize = 12.sp,
                color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
        }
        if (groupable) Box {
            TextButton(onClick = { menu = true }) { Text("⋯") }
            DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                vm.groupList.forEach { g ->
                    DropdownMenuItem(text = { Text("У групу «${g.name}»") }, onClick = { menu = false; vm.setTabGroup(tab, g.id) })
                }
                DropdownMenuItem(text = { Text("Нова група…") }, onClick = { menu = false; newGroup = true })
                if (tab.groupId != TabGroups.NO_GROUP) DropdownMenuItem(text = { Text("Прибрати з групи") }, onClick = { menu = false; vm.setTabGroup(tab, TabGroups.NO_GROUP) })
            }
        }
        TextButton(onClick = { vm.closeTab(tab) }) { Text("✕") }
    }
    if (newGroup) GroupDialog(
        "Нова група", null, vm.groupList.map { it.category }.filter { it.isNotEmpty() }.distinct(), { newGroup = false },
    ) { name, color, category -> vm.createGroup(name, color, category, tab); newGroup = false }
}

@Composable
fun WorkspacesScreen(vm: BrowserViewModel) {
    var saveDialog by remember { mutableStateOf(false) }
    var renameId by remember { mutableStateOf<String?>(null) }
    var deleteId by remember { mutableStateOf<String?>(null) }
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Робочі простори", onBack = { vm.overlay = Overlay.None }) {
            TextButton(onClick = { saveDialog = true }) { Text("Зберегти поточні") }
        }
        if (vm.workspaceList.isEmpty()) Text(
            "Збережіть поточні вкладки (разом із групами) як простір, наприклад «Робота» чи «Навчання», і перемикайтесь між ними одним дотиком.",
            Modifier.padding(16.dp), color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.7f),
        )
        LazyColumn(Modifier.fillMaxSize()) {
            items(vm.workspaceList, key = { it.id }) { ws ->
                var menu by remember { mutableStateOf(false) }
                val active = ws.id == vm.activeWorkspaceId
                Row(
                    Modifier.fillMaxWidth().padding(horizontal = 8.dp, vertical = 4.dp).clip(RoundedCornerShape(12.dp))
                        .background(if (active) MaterialTheme.colorScheme.surfaceVariant else MaterialTheme.colorScheme.surface)
                        .clickable { if (!active) vm.switchWorkspace(ws.id) else vm.overlay = Overlay.None }.padding(12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    ColorDot(ws.color, 16); Text("  ")
                    Column(Modifier.weight(1f)) {
                        Text(ws.name + if (active) " (активний)" else "", style = MaterialTheme.typography.bodyLarge, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text("${ws.tabs.size} вкладок · ${ws.groups.size} груп", fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
                    }
                    Box {
                        TextButton(onClick = { menu = true }) { Text("⋯") }
                        DropdownMenu(expanded = menu, onDismissRequest = { menu = false }) {
                            DropdownMenuItem(text = { Text("Перейменувати") }, onClick = { menu = false; renameId = ws.id })
                            DropdownMenuItem(text = { Text("Видалити") }, onClick = { menu = false; deleteId = ws.id })
                        }
                    }
                }
            }
        }
    }
    if (saveDialog) NameDialog("Новий простір", "", { saveDialog = false }) { name, color -> vm.saveWorkspace(name, color); saveDialog = false }
    renameId?.let { id ->
        NameDialog("Перейменувати", vm.workspaceList.firstOrNull { it.id == id }?.name ?: "", { renameId = null }, withColor = false) { name, _ -> vm.renameWorkspace(id, name); renameId = null }
    }
    deleteId?.let { id ->
        AlertDialog(
            onDismissRequest = { deleteId = null }, title = { Text("Видалити простір?") },
            text = { Text("Відкриті вкладки не змінюються.") },
            confirmButton = { TextButton(onClick = { vm.deleteWorkspace(id); deleteId = null }) { Text("Видалити") } },
            dismissButton = { TextButton(onClick = { deleteId = null }) { Text("Скасувати") } },
        )
    }
}

@Composable
private fun NameDialog(title: String, initial: String, onDismiss: () -> Unit, withColor: Boolean = true, onConfirm: (String, Int) -> Unit) {
    var name by remember { mutableStateOf(initial) }
    var color by remember { mutableStateOf(0) }
    AlertDialog(
        onDismissRequest = onDismiss, title = { Text(title) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(name, { name = it.take(TabGroups.MAX_NAME) }, label = { Text("Назва") }, singleLine = true)
                if (withColor) Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    LabelColors.indices.forEach { i -> ColorDot(i, 28, i == color) { color = i } }
                }
            }
        },
        confirmButton = { TextButton(onClick = { onConfirm(name, color) }, enabled = name.isNotBlank()) { Text("Готово") } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Скасувати") } },
    )
}
