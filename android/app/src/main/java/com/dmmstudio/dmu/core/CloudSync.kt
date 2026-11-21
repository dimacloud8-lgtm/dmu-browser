package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asBool
import com.dmmstudio.dmu.core.Json.asInt
import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asLong
import com.dmmstudio.dmu.core.Json.asObject
import com.dmmstudio.dmu.core.Json.asString
import java.security.GeneralSecurityException
import java.security.MessageDigest
import java.security.SecureRandom
import java.util.Base64
import java.util.TreeMap
import javax.crypto.Cipher
import javax.crypto.SecretKeyFactory
import javax.crypto.spec.GCMParameterSpec
import javax.crypto.spec.PBEKeySpec
import javax.crypto.spec.SecretKeySpec

/*
 * Хмарна синхронізація без власного сервера: один зашифрований файл `dmu-sync.dmusync` у папці, яку обирає користувач
 * (OneDrive, Google Drive, Syncthing, мережева папка тощо). Формат спільний для Android і Windows.
 * Паролі сайтів НЕ синхронізуються (їх переносить окремий експорт зашифрованого сховища).
 */

class SyncBookmark(val url: String, val title: String, val timeMillis: Long, val deleted: Boolean = false)
class SyncHistoryItem(val url: String, val title: String, val timeMillis: Long)
/** Видалення історії за період: записи з часом у [fromMillis, toMillis] видаляються на всіх пристроях; atMillis — коли видалено. */
data class SyncHistoryRange(val fromMillis: Long, val toMillis: Long, val atMillis: Long)

class SyncTab(val url: String, val title: String)
class SyncDevice(val name: String, val timeMillis: Long, val tabs: List<SyncTab>)
class SyncSettingsBlock(val timeMillis: Long, val values: Map<String, Any?>)

class SyncSnapshot(
    val bookmarks: List<SyncBookmark> = emptyList(),
    val history: List<SyncHistoryItem> = emptyList(),
    val devices: Map<String, SyncDevice> = emptyMap(),
    val settings: SyncSettingsBlock? = null,
    /** Історію очищено до цього моменту (мс): записи не пізніші за мітку на всіх пристроях видаляються. 0 — не очищали. */
    val historyClearedMillis: Long = 0L,
    val historyRanges: List<SyncHistoryRange> = emptyList(),
) {
    fun toJson(): String = Json.stringify(
        linkedMapOf(
            "format" to DATA_FORMAT, "v" to 1,
            "bookmarks" to bookmarks.map {
                linkedMapOf<String, Any?>("url" to it.url, "title" to it.title, "time" to it.timeMillis).apply { if (it.deleted) put("del", true) }
            },
            "history" to history.map { linkedMapOf("url" to it.url, "title" to it.title, "time" to it.timeMillis) },
            "devices" to devices.mapValues { (_, d) ->
                linkedMapOf("name" to d.name, "time" to d.timeMillis, "tabs" to d.tabs.map { linkedMapOf("url" to it.url, "title" to it.title) })
            },
            "settings" to settings?.let { linkedMapOf("time" to it.timeMillis, "values" to it.values) },
            "historyCleared" to historyClearedMillis.takeIf { it > 0 },
            "historyRanges" to historyRanges.takeIf { it.isNotEmpty() }?.map { linkedMapOf("from" to it.fromMillis, "to" to it.toMillis, "at" to it.atMillis) },
        )
    )

    companion object {
        const val DATA_FORMAT = "dmu-sync-data"
        const val MAX_BOOKMARKS = 2_000
        const val MAX_HISTORY = 5_000
        const val MAX_DEVICES = 20
        const val MAX_TABS = 100
        const val MAX_URL = 2_048
        const val MAX_TITLE = 300
        const val TOMBSTONE_TTL_MS = 90L * 24 * 3600 * 1000
        const val DEVICE_TTL_MS = 60L * 24 * 3600 * 1000
        private val deviceId = Regex("^[0-9a-f]{8,32}$")

        const val MAX_HISTORY_RANGES = 50
        const val RANGE_TTL_MS = 90L * 24 * 3600 * 1000

        /** Толерантний розбір списку періодів видалення (недійсні пропускаються, ліміт застосовується). */
        fun parseRanges(value: Any?): List<SyncHistoryRange> = value.asList().orEmpty().mapNotNull { v ->
            val o = v.asObject() ?: return@mapNotNull null
            val from = o["from"].asLong()
            val to = o["to"].asLong()
            if (from < 0 || to < from) null else SyncHistoryRange(from, to, o["at"].asLong())
        }.take(MAX_HISTORY_RANGES)

        fun isValidDeviceId(id: String): Boolean = deviceId.matches(id)

        /** Лише http(s) і розумна довжина: файл із хмари вважається недовіреним. */
        fun cleanUrl(url: String): String? =
            url.takeIf { it.length in 1..MAX_URL && ParsedUrl.parse(it)?.isHttp == true }

        /** Толерантний розбір: недійсні записи пропускаються, ліміти застосовуються. */
        fun fromJson(json: String): SyncSnapshot? {
            val root = Json.parseOrNull(json).asObject() ?: return null
            if (root["format"].asString() != DATA_FORMAT || root["v"].asInt() != 1) return null
            val bookmarks = root["bookmarks"].asList().orEmpty().mapNotNull { v ->
                val o = v.asObject() ?: return@mapNotNull null
                val url = cleanUrl(o["url"].asString()) ?: return@mapNotNull null
                SyncBookmark(url, o["title"].asString().take(MAX_TITLE), o["time"].asLong(), o["del"].asBool())
            }.take(MAX_BOOKMARKS * 2)
            val history = root["history"].asList().orEmpty().mapNotNull { v ->
                val o = v.asObject() ?: return@mapNotNull null
                val url = cleanUrl(o["url"].asString()) ?: return@mapNotNull null
                SyncHistoryItem(url, o["title"].asString().take(MAX_TITLE), o["time"].asLong())
            }.take(MAX_HISTORY)
            val devices = LinkedHashMap<String, SyncDevice>()
            root["devices"].asObject().orEmpty().forEach { (id, v) ->
                val o = v.asObject() ?: return@forEach
                if (!isValidDeviceId(id) || devices.size >= MAX_DEVICES) return@forEach
                val tabs = o["tabs"].asList().orEmpty().mapNotNull { t ->
                    val to = t.asObject() ?: return@mapNotNull null
                    val url = cleanUrl(to["url"].asString()) ?: return@mapNotNull null
                    SyncTab(url, to["title"].asString().take(MAX_TITLE))
                }.take(MAX_TABS)
                devices[id] = SyncDevice(o["name"].asString().take(40), o["time"].asLong(), tabs)
            }
            val settings = root["settings"].asObject()?.let { o ->
                val values = o["values"].asObject()?.filterKeys { it in SyncSettings.KEYS } ?: return@let null
                SyncSettingsBlock(o["time"].asLong(), values)
            }
            val cleared = root["historyCleared"].asLong().coerceAtLeast(0L)
            val ranges = parseRanges(root["historyRanges"])
            return SyncSnapshot(bookmarks, history.filter { it.timeMillis > cleared && !ranges.covers(it.timeMillis) }, devices, settings, cleared, ranges)
        }
    }
}

fun List<SyncHistoryRange>.covers(timeMillis: Long): Boolean = any { timeMillis in it.fromMillis..it.toMillis }

/** Злиття двох знімків: комутативне й ідемпотентне (останній запис перемагає; видалення — «надгробки»). */
object SyncMerge {
    fun merge(a: SyncSnapshot, b: SyncSnapshot, nowMillis: Long): SyncSnapshot {
        // Закладки: за URL перемагає новіший запис; за рівного часу — видалення.
        val bookmarks = LinkedHashMap<String, SyncBookmark>()
        for (x in a.bookmarks + b.bookmarks) {
            val old = bookmarks[x.url]
            if (old == null || x.timeMillis > old.timeMillis || (x.timeMillis == old.timeMillis && x.deleted && !old.deleted)) {
                bookmarks[x.url] = if (x.title.isBlank() && old != null && !x.deleted) SyncBookmark(x.url, old.title, x.timeMillis) else x
            }
        }
        val alive = bookmarks.values.filter { !it.deleted }
            .sortedWith(compareByDescending<SyncBookmark> { it.timeMillis }.thenBy { it.url })
            .take(SyncSnapshot.MAX_BOOKMARKS)
        val tombstones = bookmarks.values.filter { it.deleted && nowMillis - it.timeMillis <= SyncSnapshot.TOMBSTONE_TTL_MS }
            .sortedWith(compareByDescending<SyncBookmark> { it.timeMillis }.thenBy { it.url })
            .take(SyncSnapshot.MAX_BOOKMARKS)

        val cleared = maxOf(a.historyClearedMillis, b.historyClearedMillis)
        val ranges = (a.historyRanges + b.historyRanges)
            .groupBy { it.fromMillis to it.toMillis }.map { (_, same) -> same.maxByOrNull { it.atMillis }!! }
            .filter { nowMillis - it.atMillis <= SyncSnapshot.RANGE_TTL_MS }
            .sortedWith(compareByDescending<SyncHistoryRange> { it.atMillis }.thenBy { it.fromMillis }.thenBy { it.toMillis })
            .take(SyncSnapshot.MAX_HISTORY_RANGES)
        val history = LinkedHashMap<String, SyncHistoryItem>()
        for (x in (a.history + b.history).filter { it.timeMillis > cleared && !ranges.covers(it.timeMillis) }) {
            val old = history[x.url]
            if (old == null || x.timeMillis > old.timeMillis) {
                history[x.url] = if (x.title.isBlank() && old != null) SyncHistoryItem(x.url, old.title, x.timeMillis) else x
            }
        }
        val historyList = history.values.sortedWith(compareByDescending<SyncHistoryItem> { it.timeMillis }.thenBy { it.url })
            .take(SyncSnapshot.MAX_HISTORY)

        val devices = LinkedHashMap<String, SyncDevice>()
        for ((id, d) in a.devices.entries + b.devices.entries) {
            val old = devices[id]
            if (old == null || d.timeMillis > old.timeMillis || (d.timeMillis == old.timeMillis && deviceKey(d) > deviceKey(old))) devices[id] = d
        }
        val freshDevices = devices.entries
            .filter { nowMillis - it.value.timeMillis <= SyncSnapshot.DEVICE_TTL_MS }
            .sortedWith(compareByDescending<Map.Entry<String, SyncDevice>> { it.value.timeMillis }.thenBy { it.key })
            .take(SyncSnapshot.MAX_DEVICES)
            .associate { it.key to it.value }

        return SyncSnapshot(alive + tombstones, historyList, freshDevices, newerSettings(a.settings, b.settings), cleared, ranges)
    }

    private fun deviceKey(d: SyncDevice): String = d.name + "|" + d.tabs.joinToString(",") { it.url }

    private fun newerSettings(a: SyncSettingsBlock?, b: SyncSettingsBlock?): SyncSettingsBlock? = when {
        a == null -> b
        b == null -> a
        a.timeMillis != b.timeMillis -> if (a.timeMillis > b.timeMillis) a else b
        else -> if (SyncSettings.canonical(a.values) >= SyncSettings.canonical(b.values)) a else b   // детермінований вибір
    }
}

/** Які налаштування переносяться. Секрети, Tor-адреса, згода AI, голос TTS та політики лишаються на пристрої. */
object SyncSettings {
    val KEYS: Set<String> = setOf(
        "homepage", "searchEngine", "httpsOnly", "sendGpc", "blockTrackers", "blockThirdPartyCookies", "restoreSession",
        "translateTarget", "translateOffer", "safeBrowsing", "sleepingTabs", "sleepAfterMinutes", "themeMode", "accentColor",
        "textZoom", "backgroundDim", "forceZoom", "offerSavePasswords", "fingerprintProtection", "approximateLocation",
        "permissionAutoRevokeDays", "downloadParts", "downloadConcurrent", "downloadLimitKbps", "downloadAutoSort",
        "ttsRate", "ttsPitch", "videoRate", "videoAutoFullscreen", "videoGestures", "videoPip", "videoBackground",
    )

    fun extract(settings: Settings): Map<String, Any?> {
        val all = Json.parseOrNull(settings.toJson()).asObject().orEmpty()
        return TreeMap(all.filterKeys { it in KEYS })
    }

    /** Накладає лише дозволені ключі; значення проходять через звичайну перевірку [Settings.fromJson]. */
    fun apply(current: Settings, values: Map<String, Any?>): Settings {
        val base = LinkedHashMap(Json.parseOrNull(current.toJson()).asObject().orEmpty())
        values.forEach { (k, v) -> if (k in KEYS && v != null) base[k] = v }
        return Settings.fromJson(Json.stringify(base))
    }

    fun canonical(values: Map<String, Any?>): String = Json.stringify(TreeMap(values))

    /** Чи відрізняється хоч одне значення з [incoming] від [current]; ключів, яких немає в [incoming] (інша платформа), це не стосується. */
    fun differs(incoming: Map<String, Any?>, current: Map<String, Any?>): Boolean =
        incoming.any { (k, v) -> Json.stringify(v) != Json.stringify(current[k]) }

    fun hash(values: Map<String, Any?>): String =
        MessageDigest.getInstance("SHA-256").digest(canonical(values).toByteArray(Charsets.UTF_8)).joinToString("") { "%02x".format(it) }
}

class SyncOptions(val bookmarks: Boolean = true, val history: Boolean = true, val tabs: Boolean = true, val settings: Boolean = true) {
    fun toJson(): Map<String, Any?> = linkedMapOf("bookmarks" to bookmarks, "history" to history, "tabs" to tabs, "settings" to settings)

    companion object {
        fun fromJson(o: Map<String, Any?>?): SyncOptions =
            if (o == null) SyncOptions() else SyncOptions(o["bookmarks"].asBool(true), o["history"].asBool(true), o["tabs"].asBool(true), o["settings"].asBool(true))
    }
}

/** Налаштування синхронізації на пристрої (шлях/URI папки, перемикачі, інтервал автосинхронізації). */
class SyncConfig(
    val enabled: Boolean = false,
    val folder: String = "",
    val options: SyncOptions = SyncOptions(),
    val auto: Boolean = true,
    val intervalMinutes: Int = 15,
) {
    fun copy(
        enabled: Boolean = this.enabled, folder: String = this.folder, options: SyncOptions = this.options,
        auto: Boolean = this.auto, intervalMinutes: Int = this.intervalMinutes,
    ) = SyncConfig(enabled, folder, options, auto, intervalMinutes.coerceIn(MIN_INTERVAL, MAX_INTERVAL))

    fun toJson(): String = Json.stringify(
        linkedMapOf("enabled" to enabled, "folder" to folder, "options" to options.toJson(), "auto" to auto, "interval" to intervalMinutes)
    )

    companion object {
        const val MIN_INTERVAL = 5
        const val MAX_INTERVAL = 1_440

        fun fromJson(json: String): SyncConfig {
            val o = Json.parseOrNull(json).asObject() ?: return SyncConfig()
            return SyncConfig(
                enabled = o["enabled"].asBool(), folder = o["folder"].asString().take(2_048),
                options = SyncOptions.fromJson(o["options"].asObject()), auto = o["auto"].asBool(true),
                intervalMinutes = o["interval"].asInt(15).coerceIn(MIN_INTERVAL, MAX_INTERVAL),
            )
        }
    }
}

/** Локальний стан між синхронізаціями: потрібен, щоб відрізнити «видалено тут» від «ще не отримано». */
class SyncState(
    val deviceId: String,
    val syncedBookmarks: Set<String> = emptySet(),
    val tombstones: List<SyncBookmark> = emptyList(),
    val settingsHash: String = "",
    val settingsTime: Long = 0L,
    val lastSyncMillis: Long = 0L,
    val historyClearedMillis: Long = 0L,
    val historyRanges: List<SyncHistoryRange> = emptyList(),
) {
    fun copy(
        syncedBookmarks: Set<String> = this.syncedBookmarks, tombstones: List<SyncBookmark> = this.tombstones,
        settingsHash: String = this.settingsHash, settingsTime: Long = this.settingsTime, lastSyncMillis: Long = this.lastSyncMillis,
        historyClearedMillis: Long = this.historyClearedMillis, historyRanges: List<SyncHistoryRange> = this.historyRanges,
    ) = SyncState(deviceId, syncedBookmarks, tombstones, settingsHash, settingsTime, lastSyncMillis, historyClearedMillis, historyRanges)

    fun toJson(): String = Json.stringify(
        linkedMapOf(
            "deviceId" to deviceId, "synced" to syncedBookmarks.toList(),
            "tombstones" to tombstones.map { linkedMapOf("url" to it.url, "time" to it.timeMillis) },
            "settingsHash" to settingsHash, "settingsTime" to settingsTime, "last" to lastSyncMillis,
            "historyCleared" to historyClearedMillis,
            "historyRanges" to historyRanges.map { linkedMapOf("from" to it.fromMillis, "to" to it.toMillis, "at" to it.atMillis) },
        )
    )

    companion object {
        fun create(random: SecureRandom = SecureRandom()): SyncState =
            SyncState(ByteArray(8).also(random::nextBytes).joinToString("") { "%02x".format(it) })

        fun fromJson(json: String?, random: SecureRandom = SecureRandom()): SyncState {
            val o = json?.let { Json.parseOrNull(it).asObject() } ?: return create(random)
            val id = o["deviceId"].asString().takeIf(SyncSnapshot::isValidDeviceId) ?: return create(random)
            return SyncState(
                id,
                o["synced"].asList().orEmpty().filterIsInstance<String>().toSet(),
                o["tombstones"].asList().orEmpty().mapNotNull { v ->
                    val e = v.asObject() ?: return@mapNotNull null
                    val url = e["url"].asString().takeIf { it.isNotEmpty() } ?: return@mapNotNull null
                    SyncBookmark(url, "", e["time"].asLong(), deleted = true)
                },
                o["settingsHash"].asString(), o["settingsTime"].asLong(), o["last"].asLong(),
                o["historyCleared"].asLong().coerceAtLeast(0L),
                SyncSnapshot.parseRanges(o["historyRanges"]),
            )
        }
    }
}

class SyncLocal(val bookmarks: List<UrlRecord>, val history: List<UrlRecord>, val tabs: List<SyncTab>, val settings: Settings)

class SyncStats(val bookmarksAdded: Int, val bookmarksRemoved: Int, val historyAdded: Int, val settingsApplied: Boolean)

class SyncOutcome(
    /** Що записати у файл. */
    val toWrite: SyncSnapshot,
    /** Що застосувати локально (null — категорію вимкнено). Застосування не заміщає, а доповнює локальні дані. */
    val bookmarksLive: List<UrlRecord>?,
    val bookmarksRemoved: Set<String>,
    val historyLive: List<UrlRecord>?,
    /** > 0: локальні записи історії не пізніші за цей момент слід видалити (очищено на іншому пристрої). */
    val historyClearedBefore: Long,
    /** Нові (з іншого пристрою) періоди видалення: локальні записи з часом у них слід видалити. */
    val historyRangesToApply: List<SyncHistoryRange>,
    val settings: Settings?,
    val state: SyncState,
    val stats: SyncStats,
)

object CloudSyncEngine {
    fun sync(local: SyncLocal, remote: SyncSnapshot?, state: SyncState, options: SyncOptions, nowMillis: Long, deviceName: String): SyncOutcome {
        val remoteSnap = remote ?: SyncSnapshot()

        val localBookmarks = if (options.bookmarks) {
            val live = local.bookmarks.mapNotNull { r -> SyncSnapshot.cleanUrl(r.url)?.let { SyncBookmark(it, r.title.take(SyncSnapshot.MAX_TITLE), r.timeMillis) } }
            val liveUrls = live.mapTo(HashSet()) { it.url }
            val deletedHere = state.syncedBookmarks.filter { it !in liveUrls }.map { SyncBookmark(it, "", nowMillis, deleted = true) }
            live + deletedHere + state.tombstones
        } else emptyList()

        val localHistory = if (options.history) {
            local.history.mapNotNull { r -> SyncSnapshot.cleanUrl(r.url)?.let { SyncHistoryItem(it, r.title.take(SyncSnapshot.MAX_TITLE), r.timeMillis) } }
        } else emptyList()

        val devices = if (options.tabs) {
            mapOf(state.deviceId to SyncDevice(deviceName.take(40), nowMillis, local.tabs.take(SyncSnapshot.MAX_TABS)))
        } else emptyMap()

        val localValues = SyncSettings.extract(local.settings)
        val localHash = SyncSettings.hash(localValues)
        // Перша синхронізація: якщо в хмарі вже є налаштування, вони важливіші за типові значення нового пристрою.
        val localTime = when {
            localHash == state.settingsHash -> state.settingsTime
            state.settingsHash.isEmpty() && remoteSnap.settings != null -> 0L
            else -> nowMillis
        }
        val localSettings = if (options.settings) SyncSettingsBlock(localTime, localValues) else null

        val merged = SyncMerge.merge(SyncSnapshot(localBookmarks, localHistory, devices, localSettings, if (options.history) state.historyClearedMillis else 0L, if (options.history) state.historyRanges else emptyList()), remoteSnap, nowMillis)

        val mergedLive = merged.bookmarks.filter { !it.deleted }
        val mergedDead = merged.bookmarks.filter { it.deleted }
        val localBookmarkUrls = local.bookmarks.mapTo(HashSet()) { it.url }
        val removed = if (options.bookmarks) mergedDead.map { it.url }.filter { it in localBookmarkUrls }.toSet() else emptySet()
        val knownBookmarks = local.bookmarks.associateBy { it.url }
        val added = if (options.bookmarks) mergedLive.count { knownBookmarks[it.url] == null } else 0
        val knownHistory = local.history.mapTo(HashSet()) { it.url }
        val historyAdded = if (options.history) merged.history.count { it.url !in knownHistory } else 0

        var appliedSettings: Settings? = null
        var newHash = localHash
        var newTime = localTime
        val mergedSettings = merged.settings
        if (options.settings && mergedSettings != null) {
            if (SyncSettings.differs(mergedSettings.values, localValues)) {
                appliedSettings = SyncSettings.apply(local.settings, mergedSettings.values)
                newHash = SyncSettings.hash(SyncSettings.extract(appliedSettings))
            }
            newTime = mergedSettings.timeMillis
        }

        val newState = state.copy(
            syncedBookmarks = if (options.bookmarks) mergedLive.mapTo(LinkedHashSet()) { it.url } else state.syncedBookmarks,
            tombstones = if (options.bookmarks) mergedDead else state.tombstones,
            settingsHash = if (options.settings) newHash else state.settingsHash,
            settingsTime = if (options.settings) newTime else state.settingsTime,
            historyClearedMillis = if (options.history) merged.historyClearedMillis else state.historyClearedMillis,
            historyRanges = if (options.history) merged.historyRanges else state.historyRanges,
            lastSyncMillis = nowMillis,
        )
        return SyncOutcome(
            toWrite = merged,
            bookmarksLive = if (options.bookmarks) mergedLive.map { UrlRecord(it.url, it.title, it.timeMillis) } else null,
            bookmarksRemoved = removed,
            historyLive = if (options.history) merged.history.map { UrlRecord(it.url, it.title, it.timeMillis) } else null,
            historyClearedBefore = if (options.history && merged.historyClearedMillis > state.historyClearedMillis) merged.historyClearedMillis else 0L,
            historyRangesToApply = if (options.history) merged.historyRanges.filter { it !in state.historyRanges } else emptyList(),
            settings = appliedSettings,
            state = newState,
            stats = SyncStats(added, removed.size, historyAdded, appliedSettings != null),
        )
    }

    /** Вкладки інших пристроїв (без власного), найновіші спершу. */
    fun otherDevices(snapshot: SyncSnapshot, selfId: String): List<Pair<String, SyncDevice>> =
        snapshot.devices.entries.filter { it.key != selfId && it.value.tabs.isNotEmpty() }
            .sortedByDescending { it.value.timeMillis }.map { it.key to it.value }
}

sealed interface SyncOpen {
    class Ok(val plain: String) : SyncOpen
    data object WrongPassphrase : SyncOpen
    class Invalid(val message: String) : SyncOpen
}

/**
 * Зашифрований файл синхронізації:
 * {"format":"dmu-sync","v":1,"kdf":"PBKDF2-HMAC-SHA256","iter":N,"salt":b64,"iv":b64,"ct":b64}
 * Ключ = PBKDF2(парольна фраза UTF-8, salt, N) → 32 байти; AES-256-GCM, IV 12 байтів, тег 16 байтів у кінці ct,
 * AAD = "dmu-sync-v1". Кожен запис використовує новий salt та IV.
 */
object SyncEnvelope {
    const val FORMAT = "dmu-sync"
    const val FILE_NAME = "dmu-sync.dmusync"
    const val DEFAULT_ITERATIONS = 210_000
    const val MIN_ITERATIONS = 100_000
    const val MAX_ITERATIONS = 2_000_000
    const val MIN_PASSPHRASE = 8
    const val MAX_FILE_BYTES = 8 * 1024 * 1024
    private val AAD = "dmu-sync-v1".toByteArray(Charsets.US_ASCII)

    fun seal(plain: String, passphrase: String, random: SecureRandom = SecureRandom(), iterations: Int = DEFAULT_ITERATIONS): String {
        require(passphrase.length >= MIN_PASSPHRASE) { "Парольна фраза має містити щонайменше $MIN_PASSPHRASE символів" }
        require(iterations in MIN_ITERATIONS..MAX_ITERATIONS)
        val salt = ByteArray(16).also(random::nextBytes)
        val iv = ByteArray(12).also(random::nextBytes)
        val cipher = Cipher.getInstance("AES/GCM/NoPadding")
        cipher.init(Cipher.ENCRYPT_MODE, SecretKeySpec(deriveKey(passphrase, salt, iterations), "AES"), GCMParameterSpec(128, iv))
        cipher.updateAAD(AAD)
        val b64 = Base64.getEncoder()
        return Json.stringify(
            linkedMapOf(
                "format" to FORMAT, "v" to 1, "kdf" to "PBKDF2-HMAC-SHA256", "iter" to iterations,
                "salt" to b64.encodeToString(salt), "iv" to b64.encodeToString(iv),
                "ct" to b64.encodeToString(cipher.doFinal(plain.toByteArray(Charsets.UTF_8))),
            )
        )
    }

    fun open(text: String, passphrase: String): SyncOpen {
        if (text.length > MAX_FILE_BYTES) return SyncOpen.Invalid("Файл завеликий")
        val o = Json.parseOrNull(text).asObject() ?: return SyncOpen.Invalid("Це не файл синхронізації DMU")
        if (o["format"].asString() != FORMAT) return SyncOpen.Invalid("Це не файл синхронізації DMU")
        if (o["v"].asInt() != 1) return SyncOpen.Invalid("Непідтримувана версія файлу")
        val iterations = o["iter"].asInt()
        if (iterations !in MIN_ITERATIONS..MAX_ITERATIONS) return SyncOpen.Invalid("Некоректні параметри ключа")
        val (salt, iv, ct) = try {
            val d = Base64.getDecoder()
            Triple(d.decode(o["salt"].asString()), d.decode(o["iv"].asString()), d.decode(o["ct"].asString()))
        } catch (_: IllegalArgumentException) {
            return SyncOpen.Invalid("Пошкоджений файл")
        }
        if (salt.size != 16 || iv.size != 12 || ct.size < 16) return SyncOpen.Invalid("Пошкоджений файл")
        return try {
            val cipher = Cipher.getInstance("AES/GCM/NoPadding")
            cipher.init(Cipher.DECRYPT_MODE, SecretKeySpec(deriveKey(passphrase, salt, iterations), "AES"), GCMParameterSpec(128, iv))
            cipher.updateAAD(AAD)
            SyncOpen.Ok(String(cipher.doFinal(ct), Charsets.UTF_8))
        } catch (_: GeneralSecurityException) {
            SyncOpen.WrongPassphrase   // невірна фраза або файл змінено
        }
    }

    private fun deriveKey(passphrase: String, salt: ByteArray, iterations: Int): ByteArray {
        val spec = PBEKeySpec(passphrase.toCharArray(), salt, iterations, 256)
        try {
            return SecretKeyFactory.getInstance("PBKDF2WithHmacSHA256").generateSecret(spec).encoded
        } finally {
            spec.clearPassword()
        }
    }
}
