package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asBool
import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asLong
import com.dmmstudio.dmu.core.Json.asObject
import com.dmmstudio.dmu.core.Json.asString

data class OfflineEntry(
    val id: String, val url: String, val title: String, val file: String,
    val savedAt: Long, val bytes: Long, val auto: Boolean,
)

/**
 * Catalog of pages saved for offline reading, the sites whose pages are saved automatically,
 * and URLs requested while offline (saved by the next sync once the network is back).
 * Pure logic: files are created and deleted by the caller from the lists this class returns.
 */
class OfflineCatalog(
    entries: List<OfflineEntry> = emptyList(), autoHosts: Collection<String> = emptyList(), pending: Collection<String> = emptyList(),
) {
    companion object {
        const val MAX_ENTRIES = 200
        const val MAX_BYTES = 300L * 1024 * 1024
        const val MAX_AUTO_HOSTS = 50
        const val MAX_PENDING = 50
        const val AUTO_INTERVAL_MS = 6L * 60 * 60 * 1000

        fun isSavable(url: String): Boolean =
            url.length <= 2048 && (url.startsWith("https://", true) || url.startsWith("http://", true))

        fun fromJson(text: String): OfflineCatalog {
            val o = Json.parseOrNull(text).asObject() ?: return OfflineCatalog()
            val entries = o["entries"].asList().orEmpty().mapNotNull { v ->
                val e = v.asObject() ?: return@mapNotNull null
                val id = e["id"].asString()
                val file = e["file"].asString()
                val url = e["url"].asString()
                // File names come from our own disk: reject anything that could escape the folder.
                if (id.isEmpty() || !isSavable(url) || file.isEmpty() || '/' in file || '\\' in file || file.startsWith("."))
                    null else OfflineEntry(id, url, e["title"].asString().take(200), file, e["savedAt"].asLong(), e["bytes"].asLong().coerceAtLeast(0), e["auto"].asBool())
            }
            return OfflineCatalog(
                entries, o["autoHosts"].asList().orEmpty().filterIsInstance<String>(), o["pending"].asList().orEmpty().filterIsInstance<String>(),
            )
        }
    }

    private val items = LinkedHashMap<String, OfflineEntry>()
    private val hosts = LinkedHashSet<String>()
    private val queue = LinkedHashSet<String>()

    init {
        entries.take(MAX_ENTRIES).forEach { items[it.id] = it }
        autoHosts.map { SiteUtils.siteOf(it) }.filter { it.isNotEmpty() }.take(MAX_AUTO_HOSTS).forEach { hosts += it }
        pending.filter { isSavable(it) }.take(MAX_PENDING).forEach { queue += it }
    }

    val all: List<OfflineEntry> get() = items.values.sortedByDescending { it.savedAt }
    val autoHosts: List<String> get() = hosts.toList()
    val pending: List<String> get() = queue.toList()
    val totalBytes: Long get() = items.values.sumOf { it.bytes }

    fun get(id: String): OfflineEntry? = items[id]
    fun findByUrl(url: String): OfflineEntry? = items.values.filter { it.url == url }.maxByOrNull { it.savedAt }

    fun newId(now: Long): String = java.lang.Long.toString(now, 36) + items.size.toString(36)

    /** Adds [entry] (replacing an older copy of the same URL); returns entries whose files must be deleted. */
    fun add(entry: OfflineEntry): List<OfflineEntry> {
        val removed = ArrayList<OfflineEntry>()
        items.values.filter { it.url == entry.url && it.id != entry.id }.forEach { removed += it; items.remove(it.id) }
        items.put(entry.id, entry)?.let { if (it.file != entry.file) removed += it }
        queue.remove(entry.url)
        // Over the limits: automatic copies go first, oldest first; the new entry is never evicted.
        while (items.size > MAX_ENTRIES || totalBytes > MAX_BYTES) {
            val victim = items.values.filter { it.id != entry.id }
                .sortedWith(compareByDescending<OfflineEntry> { it.auto }.thenBy { it.savedAt }).firstOrNull() ?: break
            items.remove(victim.id)
            removed += victim
        }
        return removed
    }

    fun remove(id: String): OfflineEntry? = items.remove(id)

    fun clear(): List<OfflineEntry> = items.values.toList().also { items.clear() }

    fun addAutoHost(host: String): Boolean {
        val site = SiteUtils.siteOf(host)
        if (site.isEmpty() || (site !in hosts && hosts.size >= MAX_AUTO_HOSTS)) return false
        hosts += site
        return true
    }

    fun removeAutoHost(host: String) { hosts.remove(SiteUtils.siteOf(host)) }

    fun isAutoHost(url: String): Boolean = hostOf(url)?.let { SiteUtils.siteOf(it) in hosts } ?: false

    /** True when [url] belongs to a selected site and its last copy is older than [AUTO_INTERVAL_MS]. */
    fun shouldAutoSave(url: String, now: Long): Boolean {
        if (!isSavable(url) || !isAutoHost(url)) return false
        val last = findByUrl(url)?.savedAt ?: return true
        return now - last >= AUTO_INTERVAL_MS
    }

    /** Remembers a page the user wanted while offline. False when the queue is full or the URL is not savable. */
    fun enqueue(url: String): Boolean {
        if (!isSavable(url) || (url !in queue && queue.size >= MAX_PENDING)) return false
        queue += url
        return true
    }

    fun removePending(url: String) { queue.remove(url) }

    /** Returns the queued URLs and empties the queue (called after the network is back). */
    fun drainPending(): List<String> = queue.toList().also { queue.clear() }

    private fun hostOf(url: String): String? =
        url.substringAfter("://", "").substringBefore('/').substringBefore('?').substringBefore('#').substringAfter('@')
            .substringBefore(':').lowercase().ifEmpty { null }

    fun toJson(): String = Json.stringify(
        mapOf(
            "v" to 1, "autoHosts" to hosts.toList(), "pending" to queue.toList(),
            "entries" to items.values.map {
                mapOf("id" to it.id, "url" to it.url, "title" to it.title, "file" to it.file, "savedAt" to it.savedAt, "bytes" to it.bytes, "auto" to it.auto)
            },
        )
    )
}
