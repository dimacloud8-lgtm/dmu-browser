package com.dmmstudio.dmu.data

import android.content.ContentValues
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.provider.MediaStore
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import com.dmmstudio.dmu.core.AtomicFile
import com.dmmstudio.dmu.core.ChunkPlanner
import com.dmmstudio.dmu.core.DownloadCategory
import com.dmmstudio.dmu.core.DownloadConfig
import com.dmmstudio.dmu.core.DownloadHeaders
import com.dmmstudio.dmu.core.DownloadScheduler
import com.dmmstudio.dmu.core.DownloadState
import com.dmmstudio.dmu.core.DownloadStore
import com.dmmstudio.dmu.core.DownloadTask
import com.dmmstudio.dmu.core.FileUtils
import com.dmmstudio.dmu.core.ParsedUrl
import com.dmmstudio.dmu.core.SpeedLimiter
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.io.RandomAccessFile
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.CountDownLatch
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLongArray

/** Дані запиту, які не зберігаються на диск (cookie та User-Agent потрібні лише на час сесії). */
class DownloadRequestInfo(val userAgent: String, val cookie: String?, val referer: String?)

/**
 * Власний менеджер завантажень: паралельні частини (HTTP Range), пауза/відновлення, черга,
 * загальний ліміт швидкості, автосортування за категоріями. Стан — у [tasks] (Compose snapshot).
 * Усі зміни стану йдуть через [mutate] під одним замком; мережа працює у власному пулі потоків.
 */
class DownloadEngine(
    private val context: Context,
    private val storeFile: File,
    private val workDir: File,
    private val config: () -> DownloadConfig,
    private val onActiveChanged: (active: Boolean) -> Unit,
) {
    companion object {
        private const val BUFFER = 32 * 1024
        private const val CONNECT_TIMEOUT_MS = 15_000
        private const val READ_TIMEOUT_MS = 20_000
        private const val MAX_REDIRECTS = 5
        private const val MAX_RETRIES = 3
        private const val UI_INTERVAL_MS = 400L
        private const val SAVE_INTERVAL_MS = 3_000L
    }

    var tasks by mutableStateOf<List<DownloadTask>>(emptyList())
        private set

    private val lock = Any()
    private val store: DownloadStore = DownloadStore.fromJson(AtomicFile.read(storeFile) ?: "{}")
    private val limiter = SpeedLimiter()
    private val pool: ExecutorService = Executors.newCachedThreadPool()
    private val saver: ExecutorService = Executors.newSingleThreadExecutor()   // запис у порядку виклику, не на UI-потоці
    private val runners = ConcurrentHashMap<String, Runner>()
    private val requests = ConcurrentHashMap<String, DownloadRequestInfo>()
    private val main = Handler(Looper.getMainLooper())
    private var lastSave = 0L
    private var wasActive = false

    init {
        workDir.mkdirs()
        publish()
    }

    val hasActive: Boolean get() = tasks.any { it.state.isActive }

    // ---------- публічне API ----------

    fun enqueue(url: String, fileName: String, mime: String, info: DownloadRequestInfo, persist: Boolean): String? {
        if (ParsedUrl.parse(url)?.isHttp != true) return null
        val name = FileUtils.sanitizeFileName(fileName)
        val now = System.currentTimeMillis()
        val id: String
        synchronized(lock) {
            id = store.newId(now)
            store.put(
                DownloadTask(id, url, name, mime, now, category = DownloadCategory.of(name, mime), persist = persist)
            )
            requests[id] = info
        }
        publish(save = true)
        schedule()
        return id
    }

    fun pause(id: String) {
        val t = get(id) ?: return
        if (!t.state.isActive) return
        runners[id]?.stop(DownloadState.Paused)
        mutate(id) { it.copy(state = DownloadState.Paused, speedBps = 0) }
        schedule()
    }

    fun pauseAll() = tasks.filter { it.state.isActive }.forEach { pause(it.id) }

    /** Відновлює призупинене/невдале завантаження: ставить у чергу. Для Range-сервера докачує, інакше починає спочатку. */
    fun resume(id: String) {
        val t = get(id) ?: return
        if (t.state != DownloadState.Paused && t.state != DownloadState.Failed) return
        mutate(id) { it.copy(state = DownloadState.Queued, error = "") }
        schedule()
    }

    fun cancel(id: String) {
        val t = get(id) ?: return
        if (t.state.isFinished) return
        runners[id]?.stop(DownloadState.Cancelled)
        mutate(id) { it.copy(state = DownloadState.Cancelled, speedBps = 0) }
        if (runners[id] == null) partFile(id).delete()
        schedule()
    }

    /** Прибирає запис зі списку; активне спочатку скасовується. Готовий файл не видаляється. */
    fun remove(id: String) {
        cancel(id)
        synchronized(lock) { store.remove(id); requests.remove(id) }
        partFile(id).delete()
        publish(save = true)
    }

    fun clearFinished() {
        synchronized(lock) { store.clearFinished().forEach { requests.remove(it.id) } }
        publish(save = true)
    }

    /** Нові налаштування (ліміт швидкості, паралельність) діють одразу. */
    fun applyConfig() {
        limiter.bytesPerSecond = config().limitKbps * 1024L
        schedule()
    }

    /** Після запуску процесу: відновлені як «призупинені» залишаються такими до дії користувача. */
    fun get(id: String): DownloadTask? = synchronized(lock) { store.get(id) }

    // ---------- планувальник ----------

    private fun schedule() {
        limiter.bytesPerSecond = config().limitKbps * 1024L
        val toStart = synchronized(lock) { DownloadScheduler.nextToStart(store.all, config().concurrent) }
        for (id in toStart) {
            val runner = Runner(id)
            if (runners.putIfAbsent(id, runner) != null) continue
            mutate(id) { it.copy(state = DownloadState.Running, error = "") }
            pool.execute(runner)
        }
        publish()
    }

    /** [force] = false для частих оновлень прогресу: на диск вони потрапляють не частіше ніж раз на [SAVE_INTERVAL_MS]. */
    private fun mutate(id: String, force: Boolean = true, change: (DownloadTask) -> DownloadTask) {
        synchronized(lock) { store.update(id, change) }
        publish(save = force, throttled = !force)
    }

    private fun publish(save: Boolean = false, throttled: Boolean = false) {
        val snapshot: List<DownloadTask>
        var json: String? = null
        val now = System.currentTimeMillis()
        synchronized(lock) {
            snapshot = store.all
            if (save || (throttled && now - lastSave >= SAVE_INTERVAL_MS)) { json = store.toJson(); lastSave = now }
        }
        val active = snapshot.any { it.state.isActive }
        main.post {
            tasks = snapshot
            if (active != wasActive) { wasActive = active; onActiveChanged(active) }
        }
        json?.let { text -> saver.execute { AtomicFile.write(storeFile, text) } }
    }

    private fun partFile(id: String) = File(workDir, "$id.part")

    // ---------- виконання одного завдання ----------

    private inner class Runner(private val id: String) : Runnable {
        @Volatile private var stopState: DownloadState? = null
        private val connections = ConcurrentHashMap.newKeySet<HttpURLConnection>()

        fun stop(state: DownloadState) {
            stopState = state
            pool.execute { connections.forEach { runCatching { it.disconnect() } } }   // не на UI-потоці
        }

        private val stopped: Boolean get() = stopState != null

        override fun run() {
            try {
                execute()
            } catch (e: StopException) {
                // пауза чи скасування: стан уже виставлений викликачем
            } catch (e: Exception) {
                if (!stopped) mutate(id) { it.copy(state = DownloadState.Failed, error = describe(e), speedBps = 0) }
            } finally {
                runners.remove(id)
                if (stopState == DownloadState.Cancelled) partFile(id).delete()
                schedule()
            }
        }

        private fun execute() {
            var task = get(id) ?: return
            val info = requests[id]
            val part = partFile(id)

            // Перевірка при відновленні: файл частини має відповідати збереженому прогресу.
            if (task.received > 0 && (!part.isFile || (task.chunks.isNotEmpty() && part.length() != task.total) || !task.acceptRanges)) {
                task = task.copy(chunks = emptyList(), singleDone = 0, total = -1, acceptRanges = false, validator = "")
                part.delete()
                mutate(id) { task }
            }

            if (task.chunks.isEmpty() && task.singleDone == 0L) task = probe(task, info)
            if (stopped) throw StopException()

            if (task.chunks.isNotEmpty()) downloadRanged(task, info, part) else downloadSingle(task, info, part)
            if (stopped) throw StopException()
            finish(get(id) ?: return, part)
        }

        /** Запит Range 0-0: з'ясовує підтримку Range, розмір, валідатор і ім'я з Content-Disposition. */
        private fun probe(task: DownloadTask, info: DownloadRequestInfo?): DownloadTask {
            val conn = open(task.url, info, "bytes=0-0")
            try {
                val code = conn.responseCode
                var total = -1L
                var ranges = false
                when (code) {
                    206 -> { total = DownloadHeaders.totalFromContentRange(conn.getHeaderField("Content-Range")); ranges = total > 0 }
                    200 -> total = conn.getHeaderFieldLong("Content-Length", -1)
                    else -> throw IOException("HTTP $code")
                }
                // Ім'я файлу вже визначене браузером; за відсутності — беремо з Content-Disposition.
                val fileName = if (task.fileName == "download")
                    DownloadHeaders.fileNameFromDisposition(conn.getHeaderField("Content-Disposition")) ?: task.fileName else task.fileName
                val updated = task.copy(
                    total = total, acceptRanges = ranges, fileName = fileName,
                    validator = DownloadHeaders.validator(conn.getHeaderField("ETag"), conn.getHeaderField("Last-Modified")),
                    chunks = if (ranges) ChunkPlanner.plan(total, config().parts) else emptyList(),
                    category = DownloadCategory.of(fileName, conn.contentType ?: task.mime),
                )
                mutate(id) { updated }
                return updated
            } finally {
                connections.remove(conn); conn.disconnect()
            }
        }

        private fun downloadRanged(task: DownloadTask, info: DownloadRequestInfo?, part: File) {
            RandomAccessFile(part, "rw").use { it.setLength(task.total) }
            val done = AtomicLongArray(LongArray(task.chunks.size) { task.chunks[it].done })
            val failure = java.util.concurrent.atomic.AtomicReference<Exception?>(null)
            val pending = task.chunks.indices.filter { !task.chunks[it].finished }
            val latch = CountDownLatch(pending.size)
            val failed = AtomicBoolean(false)
            for (index in pending) {
                pool.execute {
                    try {
                        fetchChunk(task, info, part, index, done, failed)
                    } catch (e: StopException) {
                        // зупинено
                    } catch (e: Exception) {
                        failure.compareAndSet(null, e); failed.set(true)
                        pool.execute { connections.forEach { runCatching { it.disconnect() } } }
                    } finally {
                        latch.countDown()
                    }
                }
            }
            // Звітування про прогрес і швидкість, поки частини працюють.
            var lastBytes = ChunkPlanner.downloaded(task.chunks)
            var lastTime = System.currentTimeMillis()
            var speed = 0L
            while (!latch.await(UI_INTERVAL_MS, java.util.concurrent.TimeUnit.MILLISECONDS)) {
                val now = System.currentTimeMillis()
                val bytes = (0 until done.length()).sumOf { done.get(it) }
                val instant = ((bytes - lastBytes) * 1000 / (now - lastTime).coerceAtLeast(1))
                speed = if (speed == 0L) instant else (speed * 7 + instant * 3) / 10
                lastBytes = bytes; lastTime = now
                reportChunks(task, done, speed)
            }
            reportChunks(task, done, 0, force = true)
            if (!stopped) {
                failure.get()?.let { throw it }
                if ((0 until done.length()).any { done.get(it) < task.chunks[it].length }) throw IOException("Файл завантажено не повністю")
            }
        }

        private fun reportChunks(base: DownloadTask, done: AtomicLongArray, speed: Long, force: Boolean = false) {
            // Прогрес зберігається і для призупиненого завдання: останній звіт приходить уже після паузи.
            mutate(id, force = force) { cur ->
                if (cur.state.isFinished) cur
                else cur.copy(
                    chunks = base.chunks.mapIndexed { i, c -> c.copy(done = done.get(i).coerceAtMost(c.length)) },
                    speedBps = if (cur.state == DownloadState.Running) speed else 0,
                )
            }
        }

        private fun fetchChunk(task: DownloadTask, info: DownloadRequestInfo?, part: File, index: Int, done: AtomicLongArray, failed: AtomicBoolean) {
            val chunk = task.chunks[index]
            var attempt = 0
            while (done.get(index) < chunk.length) {
                if (stopped) throw StopException()
                if (failed.get()) return
                val from = chunk.start + done.get(index)
                val conn = open(task.url, info, "bytes=$from-${chunk.end}", task.validator)
                try {
                    val code = conn.responseCode
                    if (code != 206) throw IOException(if (code == 200 || code == 412) "Файл на сервері змінився або Range не підтримується" else "HTTP $code")
                    RandomAccessFile(part, "rw").use { raf ->
                        raf.seek(from)
                        val input = conn.inputStream
                        val buffer = ByteArray(BUFFER)
                        while (done.get(index) < chunk.length) {
                            if (stopped) throw StopException()
                            if (failed.get()) return
                            val want = minOf(buffer.size.toLong(), chunk.length - done.get(index)).toInt()
                            val n = input.read(buffer, 0, want)
                            if (n < 0) throw IOException("З'єднання перервано")
                            throttle(n)
                            raf.write(buffer, 0, n)
                            done.addAndGet(index, n.toLong())
                        }
                    }
                } catch (e: StopException) {
                    throw e
                } catch (e: IOException) {
                    if (stopped) throw StopException()
                    if (++attempt > MAX_RETRIES || e.message?.startsWith("Файл на сервері") == true) throw e
                    Thread.sleep(500L * attempt)
                } finally {
                    connections.remove(conn); conn.disconnect()
                }
            }
        }

        private fun downloadSingle(task: DownloadTask, info: DownloadRequestInfo?, part: File) {
            val conn = open(task.url, info, null)
            try {
                if (conn.responseCode != 200) throw IOException("HTTP ${conn.responseCode}")
                val total = conn.getHeaderFieldLong("Content-Length", -1)
                if (total > 0 && task.total <= 0) mutate(id) { it.copy(total = total) }
                var count = 0L
                var lastReport = System.currentTimeMillis()
                var lastBytes = 0L
                var speed = 0L
                part.delete()
                RandomAccessFile(part, "rw").use { raf ->
                    val input: InputStream = conn.inputStream
                    val buffer = ByteArray(BUFFER)
                    while (true) {
                        if (stopped) throw StopException()
                        val n = input.read(buffer)
                        if (n < 0) break
                        throttle(n)
                        raf.write(buffer, 0, n)
                        count += n
                        val now = System.currentTimeMillis()
                        if (now - lastReport >= UI_INTERVAL_MS) {
                            val instant = (count - lastBytes) * 1000 / (now - lastReport)
                            speed = if (speed == 0L) instant else (speed * 7 + instant * 3) / 10
                            lastReport = now; lastBytes = count
                            val snapshot = count
                            mutate(id, force = false) { if (it.state == DownloadState.Running) it.copy(singleDone = snapshot, speedBps = speed) else it }
                        }
                    }
                }
                if (total > 0 && count != total) throw IOException("Файл завантажено не повністю")
                mutate(id) { it.copy(singleDone = count, total = count) }
            } finally {
                connections.remove(conn); conn.disconnect()
            }
        }

        private fun throttle(bytes: Int) {
            val wait = limiter.reserve(bytes)
            if (wait > 0) {
                var left = wait / 1_000_000
                while (left > 0 && !stopped) { val step = minOf(left, 200L); Thread.sleep(step); left -= step }
            }
        }

        /** Відкриває з'єднання з ручною обробкою перенаправлень: без пониження https→http і без cookie на інший хост. */
        private fun open(startUrl: String, info: DownloadRequestInfo?, range: String?, validator: String = ""): HttpURLConnection {
            var url = URL(startUrl)
            val originHost = url.host
            var redirects = 0
            while (true) {
                if (stopped) throw StopException()
                val conn = url.openConnection() as HttpURLConnection
                connections.add(conn)
                conn.instanceFollowRedirects = false
                conn.connectTimeout = CONNECT_TIMEOUT_MS
                conn.readTimeout = READ_TIMEOUT_MS
                conn.setRequestProperty("Accept-Encoding", "identity")   // Range і довжина мають стосуватися самого файлу
                info?.userAgent?.takeIf { it.isNotBlank() }?.let { conn.setRequestProperty("User-Agent", it) }
                info?.referer?.takeIf { it.isNotBlank() && url.host == originHost }?.let { conn.setRequestProperty("Referer", it) }
                if (url.host == originHost) info?.cookie?.takeIf { it.isNotBlank() }?.let { conn.setRequestProperty("Cookie", it) }
                if (range != null) conn.setRequestProperty("Range", range)
                if (range != null && range != "bytes=0-0" && validator.isNotEmpty()) conn.setRequestProperty("If-Range", validator)
                val code = try { conn.responseCode } catch (e: IOException) { connections.remove(conn); conn.disconnect(); throw e }
                if (code !in intArrayOf(301, 302, 303, 307, 308)) return conn
                val location = conn.getHeaderField("Location")
                connections.remove(conn); conn.disconnect()
                if (location.isNullOrBlank() || ++redirects > MAX_REDIRECTS) throw IOException("Забагато перенаправлень")
                val next = URL(url, location)
                if (next.protocol != "http" && next.protocol != "https") throw IOException("Недозволене перенаправлення")
                if (url.protocol == "https" && next.protocol == "http") throw IOException("Перенаправлення з https на http заблоковано")
                url = next
            }
        }

        // ---------- завершення: переміщення у кінцеве місце ----------

        private fun finish(task: DownloadTask, part: File) {
            val cfg = config()
            val category = if (cfg.autoSort) task.category else DownloadCategory.Other
            val sub = if (cfg.autoSort) category.folder else ""
            val relative = "DMU" + if (sub.isEmpty()) "" else "/$sub"
            val result = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) saveToMediaStore(task, part, relative) else saveToAppDir(task, part, relative)
            part.delete()
            mutate(id) { it.copy(state = DownloadState.Completed, fileName = result.name, location = result.location, uri = result.uri, speedBps = 0, category = task.category) }
        }

        private fun saveToMediaStore(task: DownloadTask, part: File, relative: String): Saved {
            val resolver = context.contentResolver
            val collection = MediaStore.Downloads.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY)
            val name = FileUtils.uniqueFileName(task.fileName) { candidate ->
                resolver.query(
                    collection, arrayOf(MediaStore.Downloads._ID),
                    "${MediaStore.Downloads.DISPLAY_NAME}=? AND ${MediaStore.Downloads.RELATIVE_PATH}=?",
                    arrayOf(candidate, "Download/$relative/"), null,
                )?.use { it.count > 0 } ?: false
            }
            val values = ContentValues().apply {
                put(MediaStore.Downloads.DISPLAY_NAME, name)
                put(MediaStore.Downloads.MIME_TYPE, task.mime)
                put(MediaStore.Downloads.RELATIVE_PATH, "Download/$relative")
                put(MediaStore.Downloads.IS_PENDING, 1)
            }
            val uri = resolver.insert(collection, values) ?: throw IOException("Не вдалося створити файл у «Завантаженнях»")
            try {
                resolver.openOutputStream(uri)?.use { out -> part.inputStream().use { it.copyTo(out, BUFFER) } } ?: throw IOException("Не вдалося записати файл")
                resolver.update(uri, ContentValues().apply { put(MediaStore.Downloads.IS_PENDING, 0) }, null, null)
            } catch (e: Exception) {
                resolver.delete(uri, null, null)
                throw e
            }
            return Saved(name, "Download/$relative/$name", uri.toString())
        }

        /** Android 8–9: без дозволу на сховище пишемо в каталог застосунку. */
        private fun saveToAppDir(task: DownloadTask, part: File, relative: String): Saved {
            val root = context.getExternalFilesDir(android.os.Environment.DIRECTORY_DOWNLOADS) ?: context.filesDir
            val dir = File(root, relative).apply { mkdirs() }
            val name = FileUtils.uniqueFileName(task.fileName) { File(dir, it).exists() }
            val target = File(dir, name)
            if (!part.renameTo(target)) part.copyTo(target, overwrite = true)
            return Saved(name, target.absolutePath, "")
        }
    }

    private class Saved(val name: String, val location: String, val uri: String)

    private class StopException : RuntimeException()

    private fun describe(e: Exception): String = (e.message ?: e.javaClass.simpleName).take(160)
}
