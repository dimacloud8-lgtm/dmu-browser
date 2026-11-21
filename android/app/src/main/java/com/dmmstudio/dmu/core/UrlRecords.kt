package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asLong
import com.dmmstudio.dmu.core.Json.asObject
import com.dmmstudio.dmu.core.Json.asString

data class UrlRecord(val url: String, val title: String, val timeMillis: Long)

/** Newest-first list of visited/bookmarked URLs. Immutable operations return the changed list. */
class UrlRecordList(private val capacity: Int, initial: List<UrlRecord> = emptyList()) {
    var records: List<UrlRecord> = initial.take(capacity)
        private set

    fun contains(url: String): Boolean = records.any { it.url == url }

    fun search(text: String): List<UrlRecord> {
        val words = text.lowercase().split(' ').filter { it.isNotEmpty() }
        if (words.isEmpty()) return records
        return records.filter { r ->
            val haystack = (r.url + " " + r.title).lowercase()
            words.all { it in haystack }
        }
    }

    /** Inserts or moves to the front; keeps a previously known title when the new one is empty. */
    fun upsert(url: String, title: String, nowMillis: Long) {
        val known = records.firstOrNull { it.url == url }
        val resolved = title.ifBlank { known?.title.orEmpty() }
        records = (listOf(UrlRecord(url, resolved, nowMillis)) + records.filter { it.url != url }).take(capacity)
    }

    fun updateTitle(url: String, title: String) {
        if (title.isBlank()) return
        records = records.map { if (it.url == url) it.copy(title = title) else it }
    }

    fun remove(url: String) { records = records.filter { it.url != url } }

    fun removeUrls(urls: Set<String>): Int {
        val before = records.size
        records = records.filter { it.url !in urls }
        return before - records.size
    }

    /** Removes records with time in [fromMillis, toMillis]; returns how many were removed. */
    fun removeBetween(fromMillis: Long, toMillis: Long): Int {
        val before = records.size
        records = records.filter { it.timeMillis !in fromMillis..toMillis }
        return before - records.size
    }

    fun countBetween(fromMillis: Long, toMillis: Long): Int = records.count { it.timeMillis in fromMillis..toMillis }

    fun clear() { records = emptyList() }

    /**
     * Доповнює список результатом синхронізації: записи з [live] замінюють локальні за URL, адреси з [removed] видаляються,
     * а локальні записи, що з'явилися під час синхронізації, лишаються.
     */
    fun applySync(live: List<UrlRecord>, removed: Set<String>) {
        val liveUrls = live.mapTo(HashSet()) { it.url }
        val kept = records.filter { it.url !in liveUrls && it.url !in removed }
        records = (live + kept).sortedByDescending { it.timeMillis }.take(capacity)
    }

    fun toJson(): String = Json.stringify(records.map {
        linkedMapOf("url" to it.url, "title" to it.title, "time" to it.timeMillis)
    })

    companion object {
        /** Corrupt files yield an empty list; invalid entries are skipped. */
        fun fromJson(json: String, capacity: Int): UrlRecordList {
            val items = Json.parseOrNull(json).asList().orEmpty().mapNotNull { v ->
                val o = v.asObject() ?: return@mapNotNull null
                val url = o["url"].asString()
                if (url.isEmpty()) null else UrlRecord(url, o["title"].asString(), o["time"].asLong())
            }
            return UrlRecordList(capacity, items.sortedByDescending { it.timeMillis })
        }
    }
}

/** Remembered site permissions (only stored with user consent; never in private/Tor tabs). */
class PermissionRules(initial: Map<String, Map<String, Boolean>> = emptyMap()) {
    var rules: Map<String, Map<String, Boolean>> = initial
        private set

    /** Permissions that may only be denied persistently (never remembered as allowed). */
    private val denyOnly = setOf("screen", "clipboard", "mouse-lock")

    fun get(origin: String, permission: String): Boolean? = rules[origin]?.get(permission)

    fun set(origin: String, permission: String, allowed: Boolean) {
        if (allowed && permission in denyOnly) return
        val current = rules[origin].orEmpty() + (permission to allowed)
        rules = rules + (origin to current)
    }

    fun revoke(origin: String, permission: String) {
        val current = rules[origin] ?: return
        val updated = current - permission
        rules = if (updated.isEmpty()) rules - origin else rules + (origin to updated)
    }

    fun revokeOrigin(origin: String) { rules = rules - origin }

    fun clear() { rules = emptyMap() }

    fun toJson(): String = Json.stringify(rules)

    companion object {
        fun originOf(url: String): String? {
            val p = ParsedUrl.parse(url) ?: return null
            if (!p.isHttp || p.host.isEmpty()) return null
            return "${p.scheme}://${UrlUtils.normalizeHost(p.host)}" + (p.port?.let { ":$it" } ?: "")
        }

        fun fromJson(json: String): PermissionRules {
            val root = Json.parseOrNull(json).asObject() ?: return PermissionRules()
            val result = LinkedHashMap<String, Map<String, Boolean>>()
            for ((origin, value) in root) {
                val perms = value.asObject() ?: continue
                val clean = perms.mapNotNull { (k, v) -> (v as? Boolean)?.let { k to it } }.toMap()
                if (clean.isNotEmpty()) result[origin] = clean
            }
            return PermissionRules(result)
        }
    }
}
