package com.dmmstudio.dmu.browser

import android.net.Uri
import android.os.Build
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import com.dmmstudio.dmu.core.CloudSyncEngine
import com.dmmstudio.dmu.core.SyncConfig
import com.dmmstudio.dmu.core.SyncDevice
import com.dmmstudio.dmu.core.SyncLocal
import com.dmmstudio.dmu.core.SyncOptions
import com.dmmstudio.dmu.core.SyncSettings
import com.dmmstudio.dmu.core.SyncTab
import com.dmmstudio.dmu.data.AppContainer
import com.dmmstudio.dmu.data.CloudSyncRepository
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * Хмарна синхронізація: збирає локальні дані на головному потоці, обмінюється файлом поза ним і застосовує результат
 * знову на головному. Стан зберігається лише після успішного застосування, щоб збій не перетворив отримані закладки
 * на «видалені».
 */
class SyncController(private val container: AppContainer, private val vm: BrowserViewModel) {
    private val repo: CloudSyncRepository get() = container.sync

    var config by mutableStateOf(repo.config)
        private set
    var hasPassphrase by mutableStateOf(repo.hasPassphrase)
        private set
    var running by mutableStateOf(false)
        private set
    var status by mutableStateOf("")
        private set
    var statusIsError by mutableStateOf(false)
        private set
    var lastSyncMillis by mutableStateOf(0L)
        private set
    var devices by mutableStateOf<List<Pair<String, SyncDevice>>>(emptyList())
        private set

    val ready: Boolean get() = config.enabled && config.folder.isNotBlank() && hasPassphrase

    /** Керований пристрій: політика організації не повинна потрапляти в особисте хмарне сховище. */
    val settingsBlockedByPolicy: Boolean get() = container.policyRepo.isManaged
    val historyBlockedByPolicy: Boolean get() = !vm.policy.allowHistory

    init {
        lastSyncMillis = repo.loadState().lastSyncMillis
    }

    fun setFolder(uri: Uri) = update { it.copy(folder = uri.toString()) }

    fun setPassphrase(raw: String): Boolean {
        val phrase = raw.trim()
        if (phrase.length < com.dmmstudio.dmu.core.SyncEnvelope.MIN_PASSPHRASE) {
            vm.toast("Парольна фраза має містити щонайменше ${com.dmmstudio.dmu.core.SyncEnvelope.MIN_PASSPHRASE} символів")
            return false
        }
        return try {
            repo.setPassphrase(phrase)
            hasPassphrase = true
            true
        } catch (_: Exception) {
            vm.toast("Не вдалося безпечно зберегти парольну фразу")
            false
        }
    }

    fun update(transform: (SyncConfig) -> SyncConfig) {
        val next = transform(repo.config).let { it.copy(enabled = it.folder.isNotBlank()) }
        repo.saveConfig(next)
        config = next
    }

    fun setOptions(options: SyncOptions) = update { it.copy(options = options) }

    /** Повне вимкнення: забуває фразу й стан. Файл у хмарі й локальні дані не змінюються. */
    fun disable() {
        repo.reset()
        config = repo.config
        hasPassphrase = false
        devices = emptyList()
        lastSyncMillis = 0L
        status = "Синхронізацію вимкнено. Файл у папці не змінено."
        statusIsError = false
    }

    /** Автосинхронізація: при виході з застосунку й поверненні, не частіше за інтервал. */
    fun autoIfDue() {
        val cfg = config
        if (!cfg.enabled || !cfg.auto || !ready || running) return
        if (System.currentTimeMillis() - lastSyncMillis < cfg.intervalMinutes * 60_000L) return
        syncNow(manual = false)
    }

    /** Повне очищення історії на цьому пристрої: мітка потрапить в хмару при наступній синхронізації. */
    /** Видалення історії за період на цьому пристрої. */
    fun historyRangeCleared(fromMillis: Long, toMillis: Long) = repo.markHistoryRangeCleared(fromMillis, toMillis, System.currentTimeMillis())

    fun historyCleared() = repo.markHistoryCleared(System.currentTimeMillis())

    fun syncNow(manual: Boolean = true) {
        if (running) return
        if (!ready) {
            if (manual) report("Оберіть папку й задайте парольну фразу", error = true)
            return
        }
        val cfg = repo.config
        val options = SyncOptions(
            bookmarks = cfg.options.bookmarks,
            history = cfg.options.history && !historyBlockedByPolicy,
            tabs = cfg.options.tabs,
            settings = cfg.options.settings && !settingsBlockedByPolicy,
        )
        val local = SyncLocal(
            bookmarks = vm.bookmarks.items.value,
            history = vm.history.items.value,
            tabs = vm.tabs.filter { it.isRecorded && it.url.startsWith("http", ignoreCase = true) }
                .map { SyncTab(it.url, it.title) },
            settings = vm.settings,
        )
        val now = System.currentTimeMillis()
        val device = Build.MODEL.orEmpty().filter { it.isLetterOrDigit() || it in " -_." }.trim().ifEmpty { "Android" }
        running = true
        if (manual) report("Синхронізація…", error = false)
        container.scope.launch {
            val result = try {
                withContext(Dispatchers.IO) { repo.run(local, device, now) }
            } catch (e: Exception) {
                CloudSyncRepository.Result.Failed("Не вдалося синхронізувати")
            }
            withContext(Dispatchers.Main) {
                when (result) {
                    is CloudSyncRepository.Result.Failed -> report(result.message, error = true)
                    is CloudSyncRepository.Result.Ok -> apply(result, now, options)
                }
                running = false
            }
        }
    }

    private fun apply(result: CloudSyncRepository.Result.Ok, now: Long, options: SyncOptions) {
        val outcome = result.outcome
        outcome.bookmarksLive?.let { live -> container.bookmarks.mutate { it.applySync(live, outcome.bookmarksRemoved) } }
        if (outcome.historyClearedBefore > 0) container.history.mutate { it.removeBetween(0L, outcome.historyClearedBefore) }
        outcome.historyRangesToApply.forEach { r -> container.history.mutate { it.removeBetween(r.fromMillis, r.toMillis) } }
        outcome.historyLive?.let { live -> container.history.mutate { it.applySync(live, emptySet()) } }
        outcome.settings?.let { merged ->
            val values = SyncSettings.extract(merged)
            vm.updateSettings { SyncSettings.apply(it, values) }
        }
        container.bookmarks.flush()
        container.history.flush()
        repo.commitState(outcome.state)
        lastSyncMillis = now
        devices = CloudSyncEngine.otherDevices(outcome.toWrite, outcome.state.deviceId)
        val s = outcome.stats
        val parts = buildList {
            if (options.bookmarks) add("закладки +${s.bookmarksAdded}/−${s.bookmarksRemoved}")
            if (options.history) add("історія +${s.historyAdded}")
            if (s.settingsApplied) add("налаштування оновлено")
        }
        report("Синхронізовано" + if (parts.isEmpty()) "" else ": " + parts.joinToString(", "), error = false)
    }

    private fun report(text: String, error: Boolean) {
        status = text
        statusIsError = error
    }

    fun openDeviceTab(url: String) {
        vm.overlay = Overlay.None
        vm.openUrl(url)
    }
}
