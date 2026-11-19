package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class DownloadsTest {
    private fun task(id: String, at: Long, state: DownloadState = DownloadState.Queued) =
        DownloadTask(id, "https://x.com/$id.zip", "$id.zip", "application/zip", at, state)

    @Test
    fun plannerCoversEveryByteWithoutGaps() {
        for (total in listOf(1L, 1000L, 512L * 1024, 5_000_001L, 123_456_789L)) {
            for (parts in 1..8) {
                val chunks = ChunkPlanner.plan(total, parts)
                assertEquals(0L, chunks.first().start)
                assertEquals(total - 1, chunks.last().end)
                chunks.zipWithNext().forEach { (a, b) -> assertEquals(a.end + 1, b.start) }
                assertEquals(total, chunks.sumOf { it.length })
                assertTrue(chunks.size <= parts)
            }
        }
    }

    @Test
    fun plannerKeepsSmallFilesInOnePart() {
        assertEquals(1, ChunkPlanner.plan(100_000, 8).size)
        assertEquals(2, ChunkPlanner.plan(1_100_000, 8).size)
        assertEquals(emptyList<DownloadChunk>(), ChunkPlanner.plan(-1, 4))
    }

    @Test
    fun taskProgress() {
        val t = task("a", 1).copy(total = 100, chunks = listOf(DownloadChunk(0, 49, 25), DownloadChunk(50, 99, 25)), state = DownloadState.Running, speedBps = 10)
        assertEquals(50L, t.received)
        assertEquals(0.5f, t.fraction, 0.001f)
        assertEquals(5L, t.etaSeconds)
        assertEquals(-1f, task("b", 1).fraction, 0f)
        assertEquals(1f, task("c", 1, DownloadState.Completed).fraction, 0f)
    }

    @Test
    fun schedulerRespectsConcurrencyAndOrder() {
        val tasks = listOf(task("c", 3), task("a", 1), task("b", 2), task("r", 0, DownloadState.Running), task("p", 0, DownloadState.Paused))
        assertEquals(listOf("a", "b"), DownloadScheduler.nextToStart(tasks, 3))
        assertEquals(emptyList<String>(), DownloadScheduler.nextToStart(tasks, 1))
        assertEquals(listOf("a", "b", "c"), DownloadScheduler.nextToStart(tasks, 99))
    }

    @Test
    fun limiterSpacesReadsAndIsIdleWithoutLimit() {
        var now = 0L
        val limiter = SpeedLimiter { now }
        assertEquals(0L, limiter.reserve(1000))
        limiter.bytesPerSecond = 1000
        assertEquals(0L, limiter.reserve(1000))                  // перший слот: одразу
        assertEquals(1_000_000_000L, limiter.reserve(1000))      // другий: через секунду
        now = 5_000_000_000L
        assertEquals(0L, limiter.reserve(500))                   // після простою черги немає
        assertEquals(500_000_000L, limiter.reserve(10))
    }

    @Test
    fun categoriesByExtensionThenMime() {
        assertEquals(DownloadCategory.Images, DownloadCategory.of("a.JPG", null))
        assertEquals(DownloadCategory.Archives, DownloadCategory.of("a.tar.gz", null))
        assertEquals(DownloadCategory.Apps, DownloadCategory.of("app.apk", "application/octet-stream"))
        assertEquals(DownloadCategory.Video, DownloadCategory.of("noext", "video/mp4; codecs=x"))
        assertEquals(DownloadCategory.Documents, DownloadCategory.of("file", "application/pdf"))
        assertEquals(DownloadCategory.Other, DownloadCategory.of("file", "application/octet-stream"))
        assertEquals(DownloadCategory.Other, DownloadCategory.of(".hidden", null))
    }

    @Test
    fun headerParsing() {
        assertEquals(12345L, DownloadHeaders.totalFromContentRange("bytes 0-0/12345"))
        assertEquals(-1L, DownloadHeaders.totalFromContentRange("bytes 0-0/*"))
        assertEquals(-1L, DownloadHeaders.totalFromContentRange(null))
        assertEquals("\"abc\"", DownloadHeaders.validator("\"abc\"", "Mon"))
        assertEquals("Mon", DownloadHeaders.validator("W/\"weak\"", "Mon"))
        assertEquals("", DownloadHeaders.validator(null, null))
        assertEquals("a b.pdf", DownloadHeaders.fileNameFromDisposition("attachment; filename=\"a b.pdf\""))
        assertEquals("файл.txt", DownloadHeaders.fileNameFromDisposition("attachment; filename*=UTF-8''%D1%84%D0%B0%D0%B9%D0%BB.txt"))
        assertEquals("passwd", DownloadHeaders.fileNameFromDisposition("attachment; filename=\"../../etc/passwd\""))
    }

    @Test
    fun storeRoundTripAndInterruptedTasksBecomePaused() {
        val store = DownloadStore()
        store.put(task("a", 1, DownloadState.Running).copy(total = 100, chunks = listOf(DownloadChunk(0, 99, 40)), acceptRanges = true, validator = "v"))
        store.put(task("b", 2, DownloadState.Completed).copy(category = DownloadCategory.Archives, location = "Download/DMU/Archives/b.zip"))
        store.put(task("c", 3).copy(persist = false))
        val loaded = DownloadStore.fromJson(store.toJson())
        assertEquals(setOf("a", "b"), loaded.all.map { it.id }.toSet())
        val a = loaded.get("a")!!
        assertEquals(DownloadState.Paused, a.state)
        assertEquals(40L, a.received)
        assertTrue(a.acceptRanges)
        assertEquals(DownloadState.Completed, loaded.get("b")!!.state)
        assertEquals(DownloadCategory.Archives, loaded.get("b")!!.category)
    }

    @Test
    fun storeRejectsHostileRecords() {
        val bad = """{"tasks":[
            {"id":"../x","url":"https://a.com/f","state":"queued","name":"f"},
            {"id":"ok","url":"file:///etc/passwd","state":"queued","name":"f"},
            {"id":"ok2","url":"https://a.com/f","state":"bogus","name":"f"},
            {"id":"ok3","url":"https://a.com/f","state":"paused","name":"../../evil.sh","chunks":[{"s":0,"e":9,"d":999},{"s":5,"e":1,"d":0}]}
        ]}"""
        val all = DownloadStore.fromJson(bad).all
        assertEquals(listOf("ok3"), all.map { it.id })
        assertFalse('/' in all[0].fileName)
        assertEquals(1, all[0].chunks.size)
        assertEquals(10L, all[0].chunks[0].done)
    }

    @Test
    fun storeTrimsOldestFinishedFirst() {
        val store = DownloadStore()
        store.put(task("active", 0, DownloadState.Running))
        for (i in 1..DownloadStore.MAX_TASKS) store.put(task("t$i", i.toLong(), DownloadState.Completed))
        assertEquals(DownloadStore.MAX_TASKS, store.all.size)
        assertTrue(store.get("active") != null)
        assertTrue(store.get("t1") == null)
        assertEquals(DownloadStore.MAX_TASKS - 1, store.clearFinished().size)
    }

    @Test
    fun configIsClamped() {
        val c = DownloadConfig(99, 0, -5, true).normalized()
        assertEquals(DownloadConfig.MAX_PARTS, c.parts)
        assertEquals(1, c.concurrent)
        assertEquals(0, c.limitKbps)
        assertEquals(DownloadConfig(), Settings.fromJson("{}").downloadConfig())
        assertEquals(2, Settings.fromJson("""{"downloadParts":2}""").downloadConfig().parts)
    }

    @Test
    fun formatting() {
        assertEquals("512 КБ", DownloadFormat.size(512 * 1024))
        assertEquals("1.5 МБ", DownloadFormat.size(1_572_864))
        assertEquals("?", DownloadFormat.size(-1))
        assertEquals("1 хв 5 с", DownloadFormat.eta(65))
        assertEquals("", DownloadFormat.eta(-1))
    }
}
