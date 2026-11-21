package com.dmmstudio.dmu.data

import android.content.Context
import android.content.RestrictionsManager
import com.dmmstudio.dmu.core.AtomicFile
import com.dmmstudio.dmu.core.HostFilter
import com.dmmstudio.dmu.core.Json
import com.dmmstudio.dmu.core.BlockKind
import com.dmmstudio.dmu.core.Counts
import com.dmmstudio.dmu.core.PermissionLedger
import com.dmmstudio.dmu.core.PermissionRules
import com.dmmstudio.dmu.core.PrivacyStats
import com.dmmstudio.dmu.core.SiteSummary
import com.dmmstudio.dmu.core.Policy
import com.dmmstudio.dmu.core.Settings
import com.dmmstudio.dmu.core.UrlRecord
import com.dmmstudio.dmu.core.UrlRecordList
import com.dmmstudio.dmu.core.applyPolicy
import com.dmmstudio.dmu.core.withoutPolicyFields
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch
import java.io.File

/** Manual dependency wiring: one profile directory, one set of repositories per process. */
class AppContainer(context: Context) {
    val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private val profileDir = File(context.filesDir, "profile")

    val policyRepo = PolicyRepository(context)
    val settings = SettingsRepository(File(profileDir, "settings.json"), policyRepo.policy)
    val history = RecordsRepository(File(profileDir, "history.json"), 5_000, scope)
    val bookmarks = RecordsRepository(File(profileDir, "bookmarks.json"), 2_000, scope)
    val permissions = PermissionsRepository(File(profileDir, "permissions.json"), File(profileDir, "permission_ledger.json"), scope)
    val stats = StatsRepository(File(profileDir, "privacy_stats.json"), scope)
    val filters = FilterRepository(File(profileDir, "filters.txt"), policyRepo.policy)
    val sessionFile = File(profileDir, "session.json")
    val workspacesFile = File(profileDir, "workspaces.json")
    val gesturesFile = File(profileDir, "gestures.json")
    val offlineFile = File(profileDir, "offline.json")
    val offlineDir = File(profileDir, "offline")
    val vault = PasswordVault(File(profileDir, "vault.bin"))
    val aiKey = AiKeyStore(File(profileDir, "ai_key.bin"))
    val ai = AiClient()
    val sync = CloudSyncRepository(context.applicationContext, profileDir, AiKeyStore(File(profileDir, "sync_pass.bin"), "dmu_sync_pass"))
    val downloads = DownloadEngine(
        context.applicationContext, File(profileDir, "downloads.json"), File(profileDir, "downloads"),
        config = { settings.effective.value.downloadConfig() },
        onActiveChanged = { active -> if (active) DownloadService.start(context.applicationContext) },
    )
    /** Встановлюється ViewModel на час фонового відтворення; викликається кнопкою «Зупинити» у сповіщенні. */
    @Volatile var stopBackgroundMedia: (() -> Unit)? = null

    val speech = SpeechEngine(
        context.applicationContext,
        rate = { settings.effective.value.ttsRate }, pitch = { settings.effective.value.ttsPitch }, voiceName = { settings.effective.value.ttsVoice },
        onActiveChanged = { active -> if (active) SpeechService.start(context.applicationContext) },
    )
}

/** Policy comes from Android managed configuration (key `policy_json`). Invalid policy => fail closed. */
class PolicyRepository(context: Context) {
    val error: String?
    val policy: Policy

    init {
        val json = try {
            (context.getSystemService(Context.RESTRICTIONS_SERVICE) as RestrictionsManager)
                .applicationRestrictions.getString(KEY)
        } catch (_: Exception) {
            null
        }
        when (val result = if (json.isNullOrBlank()) null else Policy.parse(json)) {
            null -> { policy = Policy.NONE; error = null }
            is Policy.Result.Ok -> { policy = result.policy; error = null }
            is Policy.Result.Invalid -> { policy = Policy.NONE; error = result.message }
        }
    }

    val isManaged: Boolean get() = policy != Policy.NONE

    companion object {
        const val KEY = "policy_json"
    }
}

class SettingsRepository(private val file: File, private val policy: Policy) {
    private val user = MutableStateFlow(Settings.fromJson(AtomicFile.read(file) ?: "{}"))
    private val _effective = MutableStateFlow(user.value.applyPolicy(policy))
    val effective: StateFlow<Settings> = _effective

    /** Applies [transform] to the effective settings; policy-controlled fields are never persisted. */
    @Synchronized
    fun update(transform: (Settings) -> Settings) {
        val edited = transform(_effective.value)
        val saved = edited.withoutPolicyFields(user.value, policy)
        user.value = saved
        AtomicFile.write(file, saved.toJson())
        _effective.value = saved.applyPolicy(policy)
    }
}

class RecordsRepository(private val file: File, private val capacity: Int, private val scope: CoroutineScope) {
    private val list = UrlRecordList.fromJson(AtomicFile.read(file) ?: "[]", capacity)
    private val _items = MutableStateFlow(list.records)
    val items: StateFlow<List<UrlRecord>> = _items
    private var saveJob: Job? = null

    @Synchronized
    fun <T> mutate(block: (UrlRecordList) -> T): T {
        val result = block(list)
        _items.value = list.records
        scheduleSave()
        return result
    }

    fun upsert(url: String, title: String) = mutate { it.upsert(url, title, System.currentTimeMillis()) }

    fun updateTitle(url: String, title: String) = mutate { it.updateTitle(url, title) }

    fun remove(url: String) = mutate { it.remove(url) }

    fun clear() = mutate { it.clear() }

    @Synchronized
    fun contains(url: String): Boolean = list.contains(url)

    private fun scheduleSave() {
        saveJob?.cancel()
        saveJob = scope.launch {
            delay(400)
            flush()
        }
    }

    @Synchronized
    fun flush() {
        AtomicFile.write(file, list.toJson())
    }
}

class PermissionsRepository(private val file: File, ledgerFile: File, private val scope: CoroutineScope) {
    private val rules = PermissionRules.fromJson(AtomicFile.read(file) ?: "{}")
    private val ledger = PermissionLedger.fromJson(AtomicFile.read(ledgerFile) ?: "{}")
    private val ledgerPath = ledgerFile
    private val _items = MutableStateFlow(rules.rules)
    val items: StateFlow<Map<String, Map<String, Boolean>>> = _items

    init {
        ledger.seedMissing(allowed(), System.currentTimeMillis())
    }

    @Synchronized
    fun get(origin: String, permission: String): Boolean? = rules.get(origin, permission)

    /** [temporaryMs] > 0 makes an allow rule expire; the sweep removes it afterwards. */
    @Synchronized
    fun set(origin: String, permission: String, allowed: Boolean, temporaryMs: Long = 0L) {
        val now = System.currentTimeMillis()
        if (allowed) ledger.onGranted(origin, permission, now, if (temporaryMs > 0) now + temporaryMs else 0L)
        else ledger.forget(origin, permission)
        commit { it.set(origin, permission, allowed) }
    }

    @Synchronized
    fun revoke(origin: String, permission: String) {
        ledger.forget(origin, permission)
        commit { it.revoke(origin, permission) }
    }

    @Synchronized
    fun clear() {
        ledger.clear()
        commit { it.clear() }
    }

    /** Marks a remembered permission as used just now. */
    @Synchronized
    fun touch(origin: String, permission: String) {
        ledger.touch(origin, permission, System.currentTimeMillis())
        persistLedger()
    }

    @Synchronized
    fun ledgerEntry(origin: String, permission: String): PermissionLedger.Entry? = ledger.entry(origin, permission)

    /** Revokes expired temporary grants and "allow" rules idle for [unusedDays]; returns what was revoked. */
    @Synchronized
    fun sweep(unusedDays: Int): List<Pair<String, String>> {
        val due = ledger.due(System.currentTimeMillis(), unusedDays, allowed())
        due.forEach { (origin, permission) ->
            ledger.forget(origin, permission)
            rules.revoke(origin, permission)
        }
        if (due.isNotEmpty()) {
            _items.value = rules.rules
            persistRules()
            persistLedger()
        }
        return due
    }

    private fun allowed(): Map<String, Map<String, Boolean>> =
        rules.rules.mapValues { (_, m) -> m.filterValues { it } }.filterValues { it.isNotEmpty() }

    private fun commit(block: (PermissionRules) -> Unit) {
        block(rules)
        _items.value = rules.rules
        persistRules()
        persistLedger()
    }

    private fun persistRules() {
        val json = rules.toJson()
        scope.launch { synchronized(this@PermissionsRepository) { AtomicFile.write(file, json) } }
    }

    private fun persistLedger() {
        val json = ledger.toJson()
        scope.launch { synchronized(this@PermissionsRepository) { AtomicFile.write(ledgerPath, json) } }
    }
}

/** Thread-safe wrapper over [PrivacyStats]; requests arrive from WebView IO threads, so writes are debounced. */
class StatsRepository(private val file: File, private val scope: CoroutineScope) {
    private val stats = PrivacyStats.fromJson(AtomicFile.read(file) ?: "{}")
    private val _version = MutableStateFlow(0)

    /** Bumped on every change so Compose screens can re-read the snapshot. */
    val version: StateFlow<Int> = _version
    private var saveJob: Job? = null

    private fun today() = PrivacyStats.dayOf(System.currentTimeMillis())

    @Synchronized
    private fun mutate(block: (PrivacyStats, String) -> Unit) {
        block(stats, today())
        _version.value++
        if (saveJob?.isActive != true) {
            saveJob = scope.launch {
                delay(3_000)
                flush()
            }
        }
    }

    fun blocked(site: String, kind: BlockKind) = mutate { s, d -> s.recordBlocked(d, site, kind) }
    fun thirdParty(site: String, host: String) = mutate { s, d -> s.recordThirdParty(d, site, host) }
    fun cookie(site: String, host: String) = mutate { s, d -> s.recordCookie(d, site, host) }
    fun fingerprint(site: String) = mutate { s, d -> s.recordFingerprint(d, site) }
    fun page(site: String, secure: Boolean) = mutate { s, d -> s.recordPage(d, site, secure) }

    @Synchronized
    fun clear() {
        stats.clear()
        _version.value++
        flush()
    }

    @Synchronized
    fun flush() {
        stats.prune(today())
        AtomicFile.write(file, stats.toJson())
    }

    @Synchronized
    fun <T> read(block: (PrivacyStats, String) -> T): T = block(stats, today())

    @Synchronized
    fun todayTotals(): Counts = stats.totals(today())

    @Synchronized
    fun siteSummary(site: String, days: Int = 30): SiteSummary? =
        stats.siteSummary(site, java.time.LocalDate.parse(today()).minusDays(days.toLong()).toString())
}

class FilterRepository(private val file: File, policy: Policy) {
    val filter = HostFilter(
        policyHosts = policy.blockedDomains,
        imported = (AtomicFile.read(file, HostFilter.MAX_BYTES.toLong() * 2)?.let { HostFilter.parseList(it) } as? HostFilter.ImportResult.Ok)
            ?.hosts.orEmpty(),
    )

    /** Returns an error message or null on success. */
    fun import(text: String, merge: Boolean): String? = when (val r = filter.import(text, merge)) {
        is HostFilter.ImportResult.Error -> r.message
        is HostFilter.ImportResult.Ok -> {
            val body = "# DMU host filter list\n" + r.hosts.sorted().joinToString("\n") + "\n"
            if (AtomicFile.write(file, body)) null else "Не вдалося зберегти список."
        }
    }
}

/** Convenience for session persistence (normal tabs only). */
object SessionCodec {
    data class Saved(
        val urls: List<String>, val titles: List<String>, val selected: Int,
        val groups: List<Map<String, Any?>> = emptyList(), val assign: List<Int> = emptyList(),
    )

    fun encode(
        urls: List<String>, titles: List<String>, selected: Int,
        groups: List<Map<String, Any?>> = emptyList(), assign: List<Int> = emptyList(),
    ): String = Json.stringify(mapOf("urls" to urls, "titles" to titles, "selected" to selected, "groups" to groups, "assign" to assign))

    fun decode(json: String): Saved? {
        val o = Json.parseOrNull(json) as? Map<*, *> ?: return null
        val urls = (o["urls"] as? List<*>)?.filterIsInstance<String>() ?: return null
        val titles = (o["titles"] as? List<*>)?.filterIsInstance<String>().orEmpty()
        @Suppress("UNCHECKED_CAST")
        val groups = (o["groups"] as? List<*>)?.filterIsInstance<Map<String, Any?>>().orEmpty()
        val assign = (o["assign"] as? List<*>)?.map { (it as? Number)?.toInt() ?: 0 }.orEmpty()
        return Saved(
            urls, titles + List((urls.size - titles.size).coerceAtLeast(0)) { "" }, (o["selected"] as? Number)?.toInt() ?: 0,
            groups, assign + List((urls.size - assign.size).coerceAtLeast(0)) { 0 },
        )
    }
}
