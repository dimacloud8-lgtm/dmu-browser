package com.dmmstudio.dmu.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material3.Button
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.core.AiMode
import com.dmmstudio.dmu.core.AiModels
import com.dmmstudio.dmu.core.Settings

@Composable
fun AssistantScreen(vm: BrowserViewModel, settings: Settings) {
    var showKey by remember { mutableStateOf(false) }
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("AI-асистент", onBack = { vm.closeAssistant() }) {
            TextButton(onClick = { vm.resetAssistant() }, enabled = vm.aiTurns.isNotEmpty()) { Text("Очистити") }
            TextButton(onClick = { showKey = !showKey }) { Text("Ключ і модель") }
        }
        when {
            !settings.aiConsent -> ConsentCard(vm)
            !vm.aiHasKey || showKey -> KeyCard(vm, settings, showKey) { showKey = false }
            else -> ChatBody(vm)
        }
    }
}

@Composable
private fun ConsentCard(vm: BrowserViewModel) {
    Column(Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Text("Як працює асистент", style = MaterialTheme.typography.titleMedium)
        Text(
            "Асистент надсилає текст відкритої сторінки (до 60 000 символів), виділений фрагмент і ваші запитання в API Anthropic " +
                "(Claude) від імені вашого власного API-ключа. Запити оплачуються з вашого акаунта Anthropic. Браузер не має власного " +
                "сервера: ключ зберігається лише на цьому пристрої в зашифрованому вигляді.\n\n" +
                "Не користуйтеся асистентом на сторінках із конфіденційними даними (банк, пошта, медичні записи). " +
                "У Tor-вкладках він вимкнений.",
        )
        Button(onClick = { vm.aiGrantConsent(true) }) { Text("Розумію, дозволити") }
    }
}

@Composable
private fun KeyCard(vm: BrowserViewModel, settings: Settings, canClose: Boolean, onClose: () -> Unit) {
    var key by remember { mutableStateOf("") }
    var modelMenu by remember { mutableStateOf(false) }
    Column(Modifier.fillMaxWidth().padding(16.dp), verticalArrangement = Arrangement.spacedBy(10.dp)) {
        if (vm.aiHasKey) Text("API-ключ збережено (показати його неможливо).", fontSize = 13.sp)
        else Text("Введіть API-ключ Anthropic (console.anthropic.com → API keys). Він починається з sk-ant-.")
        OutlinedTextField(
            key, { key = it }, Modifier.fillMaxWidth(), singleLine = true,
            label = { Text(if (vm.aiHasKey) "Новий ключ" else "API-ключ") },
            visualTransformation = PasswordVisualTransformation(),
        )
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            Button(onClick = { if (vm.aiSaveKey(key)) { key = ""; onClose() } }, enabled = key.isNotBlank()) { Text("Зберегти ключ") }
            if (vm.aiHasKey) TextButton(onClick = { vm.aiRemoveKey() }) { Text("Видалити ключ") }
        }
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text("Модель", Modifier.weight(1f))
            Box {
                val current = AiModels.choices.firstOrNull { it.first == settings.aiModel }?.second ?: settings.aiModel
                TextButton(onClick = { modelMenu = true }) { Text(current) }
                DropdownMenu(modelMenu, { modelMenu = false }) {
                    AiModels.choices.forEach { (id, label) ->
                        DropdownMenuItem(text = { Text(label) }, onClick = { modelMenu = false; vm.aiSetModel(id) })
                    }
                }
            }
        }
        TextButton(onClick = { vm.aiGrantConsent(false) }) { Text("Відкликати згоду на надсилання тексту") }
        if (canClose && vm.aiHasKey) TextButton(onClick = onClose) { Text("Готово") }
    }
}

@Composable
private fun ChatBody(vm: BrowserViewModel) {
    var question by remember { mutableStateOf("") }
    val listState = rememberLazyListState()
    LaunchedEffect(vm.aiTurns.size, vm.aiTurns.lastOrNull()?.answer?.length) {
        if (vm.aiTurns.isNotEmpty()) listState.animateScrollToItem(vm.aiTurns.lastIndex)
    }
    Column(Modifier.fillMaxSize()) {
        Text(
            vm.aiPage?.title?.ifBlank { null } ?: "Поточна сторінка", Modifier.padding(horizontal = 12.dp, vertical = 6.dp),
            maxLines = 1, fontSize = 13.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.7f),
        )
        Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()).padding(horizontal = 8.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            listOf(AiMode.Summary, AiMode.KeyFacts, AiMode.Notes, AiMode.Explain).forEach { mode ->
                Button(onClick = { vm.aiRun(mode) }, enabled = !vm.aiBusy) { Text(mode.label) }
            }
        }
        Text(
            "«Пояснити» використовує виділений на сторінці текст, а якщо його немає — найскладнішу частину.",
            Modifier.padding(horizontal = 12.dp, vertical = 4.dp), fontSize = 11.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.55f),
        )
        HorizontalDivider()
        LazyColumn(Modifier.weight(1f).fillMaxWidth().padding(horizontal = 12.dp), state = listState, verticalArrangement = Arrangement.spacedBy(10.dp)) {
            if (vm.aiTurns.isEmpty()) item {
                Text(
                    "Оберіть дію або поставте запитання про сторінку.", Modifier.padding(top = 16.dp),
                    color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f),
                )
            }
            items(vm.aiTurns.size) { i ->
                val turn = vm.aiTurns[i]
                Column(Modifier.fillMaxWidth().padding(top = 8.dp)) {
                    Text(turn.question, fontSize = 13.sp, color = MaterialTheme.colorScheme.primary)
                    SelectionContainer {
                        Text(
                            turn.answer.ifEmpty { if (vm.aiBusy && i == vm.aiTurns.lastIndex) "…" else "" },
                            Modifier.padding(top = 4.dp),
                            color = if (turn.failed) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface,
                        )
                    }
                }
            }
            if (vm.aiNote.isNotEmpty()) item {
                Text(vm.aiNote, Modifier.padding(vertical = 6.dp), fontSize = 12.sp, color = MaterialTheme.colorScheme.error)
            }
        }
        if (vm.aiBusy) LinearProgressIndicator(Modifier.fillMaxWidth())
        HorizontalDivider()
        Row(Modifier.fillMaxWidth().padding(8.dp), verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(
                question, { question = it }, Modifier.weight(1f), placeholder = { Text("Запитання про сторінку") }, maxLines = 3,
            )
            if (vm.aiBusy) TextButton(onClick = { vm.aiCancel() }) { Text("Стоп") }
            else TextButton(
                onClick = { vm.aiRun(AiMode.Ask, question); question = "" },
                enabled = question.isNotBlank(),
            ) { Text("Надіслати") }
        }
    }
}
