package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asBool
import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asLong
import com.dmmstudio.dmu.core.Json.asObject
import com.dmmstudio.dmu.core.Json.asString

/** Налаштування менеджера завантажень (з [Settings]). */
data class DownloadConfig(
    val parts: Int = 4,          // 1..8 паралельних частин одного файлу
    val concurrent: Int = 3,     // 1..5 файлів одночасно
    val limitKbps: Int = 0,      // 0 = без обмеження; загальний ліміт, КБ/с
    val autoSort: Boolean = true,
) {
    companion object {
        const val MAX_PARTS = 8
        const val MAX_CONCURRENT = 5
        const val MAX_LIMIT_KBPS = 100_000
    }

    fun normalized() = DownloadConfig(
        parts.coerceIn(1, MAX_PARTS), concurrent.coerceIn(1, MAX_CONCURRENT),
        limitKbps.coerceIn(0, MAX_LIMIT_KBPS), autoSort,
    )
}

/** Категорії для автоматичного сортування файлів. */
enum class DownloadCategory(val key: String, val folder: String, val label: String) {
    Images("images", "Images", "Зображення"),
    Video("video", "Video", "Відео"),
    Audio("audio", "Audio", "Аудіо"),
    Documents("documents", "Documents", "Документи"),
    Archives("archives", "Archives", "Архіви"),
    Apps("apps", "Apps", "Програми"),
    Other("other", "Other", "Інше");

    companion object {
        private val byExtension: Map<String, DownloadCategory> = buildMap {
            fun put(category: DownloadCategory, vararg ext: String) = ext.forEach { this[it] = category }
            put(Images, "jpg", "jpeg", "png", "gif", "webp", "bmp", "svg", "heic", "heif", "avif", "tif", "tiff", "ico")
            put(Video, "mp4", "mkv", "webm", "avi", "mov", "m4v", "3gp", "flv", "wmv", "ts")
            put(Audio, "mp3", "m4a", "aac", "ogg", "oga", "opus", "wav", "flac", "wma", "amr")
            put(Documents, "pdf", "doc", "docx", "xls", "xlsx", "ppt", "pptx", "odt", "ods", "odp", "txt", "rtf", "csv", "epub", "fb2", "md", "html", "htm", "mhtml", "json", "xml")
            put(Archives, "zip", "rar", "7z", "tar", "gz", "tgz", "bz2", "xz", "zst")
            put(Apps, "apk", "apks", "xapk", "aab", "exe", "msi", "dmg", "deb", "rpm", "appimage")
        }

        fun fromKey(key: String): DownloadCategory? = entries.firstOrNull { it.key == key }

        fun of(fileName: String, mime: String?): DownloadCategory {
            val dot = fileName.lastIndexOf('.')
            if (dot > 0 && dot < fileName.lastIndex) byExtension[fileName.substring(dot + 1).lowercase()]?.let { return it }
            val m = mime?.substringBefore(';')?.trim()?.lowercase().orEmpty()
            return when {
                m.startsWith("image/") -> Images
                m.startsWith("video/") -> Video
                m.startsWith("audio/") -> Audio
                m.startsWith("text/") || m == "application/pdf" -> Documents
                m == "application/zip" || m == "application/x-rar-compressed" || m == "application/gzip" || m == "application/x-7z-compressed" -> Archives
                m == "application/vnd.android.package-archive" -> Apps
                else -> Other
            }
        }
    }
}

enum class DownloadState(val key: String) {
    Queued("queued"), Running("running"), Paused("paused"), Completed("completed"), Failed("failed"), Cancelled("cancelled");

    val isActive: Boolean get() = this == Queued || this == Running
    val isFinished: Boolean get() = this == Completed || this == Failed || this == Cancelled

    companion object {
        fun fromKey(key: String): DownloadState? = entries.firstOrNull { it.key == key }
    }
}

/** Діапазон байтів [start, end] (включно) та скільки з нього вже завантажено. */
data class DownloadChunk(val start: Long, val end: Long, val done: Long = 0) {
    val length: Long get() = end - start + 1
    val remaining: Long get() = (length - done).coerceAtLeast(0)
    val finished: Boolean get() = done >= length
    val nextByte: Long get() = start + done
}

object ChunkPlanner {
    const val MIN_CHUNK = 512L * 1024

    /** Ділить [total] байтів на не більше ніж [maxParts] рівних частин (кожна не менша за [MIN_CHUNK], крім єдиної). */
    fun plan(total: Long, maxParts: Int): List<DownloadChunk> {
        if (total <= 0) return emptyList()
        val parts = minOf(maxParts.coerceIn(1, DownloadConfig.MAX_PARTS).toLong(), maxOf(1L, total / MIN_CHUNK)).toInt()
        val base = total / parts
        val extra = total % parts
        var start = 0L
        return List(parts) { i ->
            val length = base + if (i < extra) 1 else 0
            DownloadChunk(start, start + length - 1).also { start += length }
        }
    }

    fun downloaded(chunks: List<DownloadChunk>): Long = chunks.sumOf { it.done }
}

/**
 * Один запис завантаження. [total] = -1, якщо розмір невідомий; [chunks] порожній, якщо сервер не підтримує Range
 * (тоді [singleDone] — лічильник єдиного потоку, а відновлення починається з нуля).
 */
data class DownloadTask(
    val id: String,
    val url: String,
    val fileName: String,
    val mime: String,
    val createdAt: Long,
    val state: DownloadState = DownloadState.Queued,
    val total: Long = -1,
    val chunks: List<DownloadChunk> = emptyList(),
    val singleDone: Long = 0,
    val acceptRanges: Boolean = false,
    val validator: String = "",       // ETag або Last-Modified: перевіряється при відновленні
    val category: DownloadCategory = DownloadCategory.Other,
    val error: String = "",
    val location: String = "",        // відображуваний шлях готового файлу
    val uri: String = "",             // content:// для відкриття (Android 10+)
    // Лише в пам'яті:
    val persist: Boolean = true,
    val speedBps: Long = 0,
) {
    val received: Long get() = if (chunks.isEmpty()) singleDone else ChunkPlanner.downloaded(chunks)

    /** 0f..1f або -1f, якщо розмір невідомий. */
    val fraction: Float
        get() = when {
            state == DownloadState.Completed -> 1f
            total > 0 -> (received.toDouble() / total).toFloat().coerceIn(0f, 1f)
            else -> -1f
        }

    /** Секунди до завершення або -1, якщо невідомо. */
    val etaSeconds: Long
        get() = if (state == DownloadState.Running && speedBps > 0 && total > 0) ((total - received).coerceAtLeast(0) / speedBps) else -1
}

object DownloadScheduler {
    /** Ідентифікатори завдань у черзі, які слід запустити зараз (за порядком додавання), з урахуванням ліміту паралельності. */
    fun nextToStart(tasks: List<DownloadTask>, maxConcurrent: Int): List<String> {
        val running = tasks.count { it.state == DownloadState.Running }
        val free = (maxConcurrent.coerceIn(1, DownloadConfig.MAX_CONCURRENT) - running).coerceAtLeast(0)
        return tasks.filter { it.state == DownloadState.Queued }.sortedBy { it.createdAt }.take(free).map { it.id }
    }
}

/**
 * Загальний обмежувач швидкості: кожне читання резервує часовий слот.
 * [reserve] повертає, скільки наносекунд потрібно почекати перед наступним читанням.
 */
class SpeedLimiter(private val clock: () -> Long = System::nanoTime) {
    @Volatile var bytesPerSecond: Long = 0
    private var nextFree = 0L

    @Synchronized
    fun reserve(bytes: Int): Long {
        val limit = bytesPerSecond
        if (limit <= 0 || bytes <= 0) return 0
        val now = clock()
        val start = maxOf(nextFree, now)
        nextFree = start + bytes.toLong() * 1_000_000_000L / limit
        return start - now
    }
}

/** Розбір заголовків відповіді сервера. */
object DownloadHeaders {
    // Приклад: "bytes 0-0/12345" -> 12345; невідомий розмір (зірочка після слеша) -> -1.
    // Не писати слеш із зірочкою в KDoc: Kotlin трактує це як вкладений коментар.
    fun totalFromContentRange(value: String?): Long {
        val total = value?.substringAfter('/', "")?.trim().orEmpty()
        return total.toLongOrNull()?.takeIf { it >= 0 } ?: -1
    }

    fun validator(etag: String?, lastModified: String?): String =
        (etag?.takeIf { it.isNotBlank() && !it.startsWith("W/") } ?: lastModified?.takeIf { it.isNotBlank() }.orEmpty()).take(200)

    fun fileNameFromDisposition(value: String?): String? {
        if (value.isNullOrBlank()) return null
        Regex("filename\\*\\s*=\\s*[^']*'[^']*'([^;]+)", RegexOption.IGNORE_CASE).find(value)?.groupValues?.get(1)?.trim()?.let { raw ->
            val decoded = try { java.net.URLDecoder.decode(raw.replace("+", "%2B"), "UTF-8") } catch (_: Exception) { raw }
            return FileUtils.sanitizeFileName(decoded)
        }
        Regex("filename\\s*=\\s*\"?([^\";]+)\"?", RegexOption.IGNORE_CASE).find(value)?.groupValues?.get(1)?.trim()
            ?.let { return FileUtils.sanitizeFileName(it) }
        return null
    }
}

/** Список завдань із обмеженням розміру історії та збереженням у JSON. */
class DownloadStore(tasks: List<DownloadTask> = emptyList()) {
    companion object {
        const val MAX_TASKS = 200

        fun fromJson(text: String): DownloadStore {
            val list = Json.parseOrNull(text).asObject()?.get("tasks").asList().orEmpty().mapNotNull { v ->
                val o = v.asObject() ?: return@mapNotNull null
                val id = o["id"].asString()
                val url = o["url"].asString()
                if (id.isEmpty() || '/' in id || '\\' in id || ParsedUrl.parse(url)?.isHttp != true) return@mapNotNull null
                val state = DownloadState.fromKey(o["state"].asString()) ?: return@mapNotNull null
                val chunks = o["chunks"].asList().orEmpty().mapNotNull { c ->
                    val co = c.asObject() ?: return@mapNotNull null
                    val s = co["s"].asLong(-1)
                    val e = co["e"].asLong(-1)
                    if (s < 0 || e < s) null else DownloadChunk(s, e, co["d"].asLong().coerceIn(0, e - s + 1))
                }.take(DownloadConfig.MAX_PARTS)
                val name = FileUtils.sanitizeFileName(o["name"].asString())
                DownloadTask(
                    id, url, name, o["mime"].asString("application/octet-stream"), o["at"].asLong(),
                    // Процес міг завершитися посеред завантаження: активні стають призупиненими.
                    state = if (state.isActive) DownloadState.Paused else state,
                    total = o["total"].asLong(-1), chunks = chunks, singleDone = o["single"].asLong().coerceAtLeast(0),
                    acceptRanges = o["ranges"].asBool(), validator = o["validator"].asString(),
                    category = DownloadCategory.fromKey(o["cat"].asString()) ?: DownloadCategory.of(name, null),
                    error = o["error"].asString().take(200), location = o["location"].asString().take(500), uri = o["uri"].asString().take(500),
                )
            }
            return DownloadStore(list)
        }
    }

    private val items = LinkedHashMap<String, DownloadTask>()

    init { tasks.forEach { items[it.id] = it }; trim() }

    val all: List<DownloadTask> get() = items.values.sortedByDescending { it.createdAt }
    fun get(id: String): DownloadTask? = items[id]

    fun put(task: DownloadTask) { items[task.id] = task; trim() }

    fun update(id: String, change: (DownloadTask) -> DownloadTask): DownloadTask? =
        items[id]?.let(change)?.also { items[id] = it }

    fun remove(id: String): DownloadTask? = items.remove(id)

    /** Видаляє всі завершені (успішні, невдалі, скасовані); повертає видалені. */
    fun clearFinished(): List<DownloadTask> =
        items.values.filter { it.state.isFinished }.also { list -> list.forEach { items.remove(it.id) } }

    fun newId(now: Long): String = java.lang.Long.toString(now, 36) + java.lang.Integer.toString(items.size, 36)

    /** Історія обмежена: найстаріші завершені записи видаляються першими. */
    private fun trim() {
        while (items.size > MAX_TASKS) {
            val victim = items.values.filter { it.state.isFinished }.minByOrNull { it.createdAt } ?: break
            items.remove(victim.id)
        }
    }

    fun toJson(): String = Json.stringify(
        mapOf(
            "v" to 1,
            "tasks" to items.values.filter { it.persist }.map {
                mapOf(
                    "id" to it.id, "url" to it.url, "name" to it.fileName, "mime" to it.mime, "at" to it.createdAt,
                    "state" to it.state.key, "total" to it.total, "single" to it.singleDone, "ranges" to it.acceptRanges,
                    "validator" to it.validator, "cat" to it.category.key, "error" to it.error, "location" to it.location, "uri" to it.uri,
                    "chunks" to it.chunks.map { c -> mapOf("s" to c.start, "e" to c.end, "d" to c.done) },
                )
            },
        )
    )
}

object DownloadFormat {
    fun size(bytes: Long): String = when {
        bytes < 0 -> "?"
        bytes < 1024 -> "$bytes Б"
        bytes < 1024L * 1024 -> "${bytes / 1024} КБ"
        bytes < 1024L * 1024 * 1024 -> String.format(java.util.Locale.US, "%.1f МБ", bytes / 1048576.0)
        else -> String.format(java.util.Locale.US, "%.2f ГБ", bytes / 1073741824.0)
    }

    fun eta(seconds: Long): String = when {
        seconds < 0 -> ""
        seconds < 60 -> "$seconds с"
        seconds < 3600 -> "${seconds / 60} хв ${seconds % 60} с"
        else -> "${seconds / 3600} год ${(seconds % 3600) / 60} хв"
    }
}
