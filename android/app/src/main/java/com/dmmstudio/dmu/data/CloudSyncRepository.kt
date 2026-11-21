package com.dmmstudio.dmu.data

import android.content.Context
import android.net.Uri
import com.dmmstudio.dmu.core.AtomicFile
import com.dmmstudio.dmu.core.CloudSyncEngine
import com.dmmstudio.dmu.core.SyncConfig
import com.dmmstudio.dmu.core.SyncEnvelope
import com.dmmstudio.dmu.core.SyncLocal
import com.dmmstudio.dmu.core.SyncOpen
import com.dmmstudio.dmu.core.SyncOutcome
import com.dmmstudio.dmu.core.SyncSnapshot
import com.dmmstudio.dmu.core.SyncHistoryRange
import com.dmmstudio.dmu.core.SyncState
import java.io.File
import java.io.IOException

/**
 * Конфігурація, стан і обмін файлом синхронізації. Парольна фраза зберігається зашифрованою ключем Android Keystore.
 * Метод [run] блокуючий: викликати поза головним потоком.
 */
class CloudSyncRepository(private val context: Context, dir: File, private val passphrase: AiKeyStore) {
    sealed interface Result {
        class Ok(val outcome: SyncOutcome) : Result
        class Failed(val message: String, val needsPassphrase: Boolean = false, val needsFolder: Boolean = false) : Result
    }

    private val configFile = File(dir, "sync_config.json")
    private val stateFile = File(dir, "sync_state.json")

    @Volatile var config: SyncConfig = SyncConfig.fromJson(AtomicFile.read(configFile) ?: "{}")
        private set

    val hasPassphrase: Boolean get() = passphrase.has

    @Synchronized
    fun saveConfig(value: SyncConfig) {
        config = value
        AtomicFile.write(configFile, value.toJson())
    }

    fun setPassphrase(value: String) = passphrase.set(value)

    /** Стан читається щоразу з диска: він змінюється лише після успішного застосування результату. */
    @Synchronized
    fun loadState(): SyncState {
        val state = SyncState.fromJson(AtomicFile.read(stateFile))
        if (!stateFile.isFile) AtomicFile.write(stateFile, state.toJson())
        return state
    }

    @Synchronized
    fun commitState(state: SyncState) {
        AtomicFile.write(stateFile, state.toJson())
    }

    /** Користувач очистив історію: наступна синхронізація поширить мітку на інші пристрої. */
    @Synchronized
    fun markHistoryCleared(nowMillis: Long) {
        if (!config.enabled) return
        commitState(loadState().copy(historyClearedMillis = nowMillis))
    }

    /** Користувач видалив історію за період [fromMillis, toMillis]: його буде поширено при наступній синхронізації. */
    @Synchronized
    fun markHistoryRangeCleared(fromMillis: Long, toMillis: Long, nowMillis: Long) {
        if (!config.enabled || toMillis < fromMillis) return
        val state = loadState()
        commitState(state.copy(historyRanges = (state.historyRanges + SyncHistoryRange(fromMillis, toMillis, nowMillis)).takeLast(SyncSnapshot.MAX_HISTORY_RANGES)))
    }

    /** Вимкнення: забуває фразу й стан (наступне вмикання почнеться з чистого стану й не вважатиме закладки видаленими). */
    @Synchronized
    fun reset() {
        passphrase.clear()
        stateFile.delete()
        saveConfig(config.copy(enabled = false))
    }

    fun run(local: SyncLocal, deviceName: String, nowMillis: Long): Result {
        val cfg = config
        if (!cfg.enabled || cfg.folder.isBlank()) return Result.Failed("Синхронізацію не налаштовано", needsFolder = true)
        val phrase = passphrase.get() ?: return Result.Failed("Введіть парольну фразу синхронізації", needsPassphrase = true)
        val folder = try {
            SafFolder(context.contentResolver, Uri.parse(cfg.folder))
        } catch (_: IllegalArgumentException) {
            return Result.Failed("Папку не знайдено: оберіть її знову", needsFolder = true)
        }
        val bytes = try {
            folder.read(SyncEnvelope.FILE_NAME, SyncEnvelope.MAX_FILE_BYTES)
        } catch (_: SecurityException) {
            return Result.Failed("Немає доступу до папки: оберіть її знову", needsFolder = true)
        } catch (e: IOException) {
            return Result.Failed(e.message ?: "Не вдалося прочитати файл синхронізації")
        }
        val remote: SyncSnapshot? = if (bytes == null) null else when (val opened = SyncEnvelope.open(String(bytes, Charsets.UTF_8), phrase)) {
            is SyncOpen.Ok -> SyncSnapshot.fromJson(opened.plain) ?: return Result.Failed("Файл синхронізації пошкоджено або має новішу версію")
            SyncOpen.WrongPassphrase -> return Result.Failed("Невірна парольна фраза або файл змінено", needsPassphrase = true)
            is SyncOpen.Invalid -> return Result.Failed(opened.message)
        }
        val outcome = CloudSyncEngine.sync(local, remote, loadState(), cfg.options, nowMillis, deviceName)
        val sealed = SyncEnvelope.seal(outcome.toWrite.toJson(), phrase).toByteArray(Charsets.UTF_8)
        try {
            folder.write(SyncEnvelope.FILE_NAME, sealed)
        } catch (_: SecurityException) {
            return Result.Failed("Немає доступу до папки: оберіть її знову", needsFolder = true)
        } catch (e: IOException) {
            return Result.Failed(e.message ?: "Не вдалося записати файл синхронізації")
        }
        return Result.Ok(outcome)
    }
}
