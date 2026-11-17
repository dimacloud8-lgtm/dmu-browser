package com.dmmstudio.dmu.data

import android.content.Context
import android.content.RestrictionsManager
import com.dmmstudio.dmu.core.AtomicFile
import com.dmmstudio.dmu.core.HostFilter
import com.dmmstudio.dmu.core.Json
import com.dmmstudio.dmu.core.PermissionRules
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
    val permissions = PermissionsRepository(File(profileDir, "permissions.json"), scope)
    val filters = FilterRepository(File(profileDir, "filters.txt"), policyRepo.policy)
    val sessionFile = File(profileDir, "session.json")
    val vault = PasswordVault(File(profileDir, "vault.bin"))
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

class PermissionsRepository(private val file: File, private val scope: CoroutineScope) {
    private val rules = PermissionRules.fromJson(AtomicFile.read(file) ?: "{}")
    private val _items = MutableStateFlow(rules.rules)
    val items: StateFlow<Map<String, Map<String, Boolean>>> = _items

    @Synchronized
    fun get(origin: String, permission: String): Boolean? = rules.get(origin, permission)

    @Synchronized
    fun set(origin: String, permission: String, allowed: Boolean) = commit { it.set(origin, permission, allowed) }

    @Synchronized
    fun revoke(origin: String, permission: String) = commit { it.revoke(origin, permission) }

    @Synchronized
    fun clear() = commit { it.clear() }

    private fun commit(block: (PermissionRules) -> Unit) {
        block(rules)
        _items.value = rules.rules
        scope.launch { synchronized(this@PermissionsRepository) { AtomicFile.write(file, rules.toJson()) } }
    }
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
    data class Saved(val urls: List<String>, val titles: List<String>, val selected: Int)

    fun encode(urls: List<String>, titles: List<String>, selected: Int): String =
        Json.stringify(mapOf("urls" to urls, "titles" to titles, "selected" to selected))

    fun decode(json: String): Saved? {
        val o = Json.parseOrNull(json) as? Map<*, *> ?: return null
        val urls = (o["urls"] as? List<*>)?.filterIsInstance<String>() ?: return null
        val titles = (o["titles"] as? List<*>)?.filterIsInstance<String>().orEmpty()
        return Saved(urls, titles + List((urls.size - titles.size).coerceAtLeast(0)) { "" }, (o["selected"] as? Number)?.toInt() ?: 0)
    }
}
