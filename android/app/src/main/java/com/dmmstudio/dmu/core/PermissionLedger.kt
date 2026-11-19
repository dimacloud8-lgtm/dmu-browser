package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asLong
import com.dmmstudio.dmu.core.Json.asObject

/**
 * Usage bookkeeping for remembered "allow" decisions: when a permission was granted, last used and
 * (for temporary access) when it expires. Pure logic: the caller supplies the clock and applies the result.
 */
class PermissionLedger(initial: Map<String, Entry> = emptyMap()) {
    data class Entry(val grantedAt: Long, val lastUsedAt: Long, val expiresAt: Long)

    private val entries = LinkedHashMap(initial)

    private fun key(origin: String, permission: String) = "$origin|$permission"

    fun entry(origin: String, permission: String): Entry? = entries[key(origin, permission)]

    fun onGranted(origin: String, permission: String, now: Long, expiresAt: Long = 0L) {
        entries[key(origin, permission)] = Entry(now, now, expiresAt)
    }

    fun touch(origin: String, permission: String, now: Long) {
        val k = key(origin, permission)
        entries[k] = entries[k]?.copy(lastUsedAt = now) ?: return
    }

    fun forget(origin: String, permission: String) {
        entries.remove(key(origin, permission))
    }

    fun clear() = entries.clear()

    /** Rules that existed before the ledger get "now" as their starting point (never revoked retroactively). */
    fun seedMissing(allowed: Map<String, Map<String, Boolean>>, now: Long) {
        for ((origin, perms) in allowed) for ((perm, ok) in perms) {
            if (ok && key(origin, perm) !in entries) entries[key(origin, perm)] = Entry(now, now, 0L)
        }
    }

    /** (origin, permission) pairs whose allow-rule must be removed: expired, or unused for [unusedDays]. */
    fun due(now: Long, unusedDays: Int, allowed: Map<String, Map<String, Boolean>>): List<Pair<String, String>> {
        val limit = unusedDays.toLong() * DAY_MS
        val result = ArrayList<Pair<String, String>>()
        for ((origin, perms) in allowed) for ((perm, ok) in perms) {
            if (!ok) continue
            val e = entries[key(origin, perm)] ?: continue
            val expired = e.expiresAt in 1..now
            val idle = unusedDays > 0 && now - e.lastUsedAt >= limit
            if (expired || idle) result += origin to perm
        }
        return result
    }

    fun toJson(): String = Json.stringify(entries.mapValues { (_, e) -> listOf(e.grantedAt, e.lastUsedAt, e.expiresAt) })

    companion object {
        const val DAY_MS = 86_400_000L

        fun fromJson(json: String): PermissionLedger {
            val root = Json.parseOrNull(json).asObject() ?: return PermissionLedger()
            val map = LinkedHashMap<String, Entry>()
            for ((k, v) in root) {
                val l = (v as? List<*>) ?: continue
                if (l.size < 3 || !k.contains('|')) continue
                map[k] = Entry(l[0].asLong(), l[1].asLong(), l[2].asLong())
            }
            return PermissionLedger(map)
        }
    }
}
