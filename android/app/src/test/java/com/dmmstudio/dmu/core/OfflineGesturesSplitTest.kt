package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class OfflineGesturesSplitTest {
    private fun e(id: String, url: String, at: Long, bytes: Long = 10, auto: Boolean = false) =
        OfflineEntry(id, url, "t", "$id.mht", at, bytes, auto)

    @Test
    fun addReplacesSameUrlAndReportsFiles() {
        val c = OfflineCatalog()
        assertTrue(c.add(e("a", "https://x.com/1", 1)).isEmpty())
        val removed = c.add(e("b", "https://x.com/1", 2))
        assertEquals(listOf("a"), removed.map { it.id })
        assertEquals(listOf("b"), c.all.map { it.id })
        assertEquals("b", c.findByUrl("https://x.com/1")!!.id)
    }

    @Test
    fun evictsAutoCopiesFirstThenOldest() {
        val c = OfflineCatalog()
        c.add(e("manual-old", "https://a.com", 1, bytes = 100L * 1024 * 1024))
        c.add(e("auto-new", "https://b.com", 9, bytes = 100L * 1024 * 1024, auto = true))
        c.add(e("manual-new", "https://c.com", 8, bytes = 100L * 1024 * 1024))
        val removed = c.add(e("big", "https://d.com", 10, bytes = 100L * 1024 * 1024))
        assertEquals(listOf("auto-new"), removed.map { it.id })     // auto goes before older manual copies
        assertTrue(c.totalBytes <= OfflineCatalog.MAX_BYTES)
        val removed2 = c.add(e("huge", "https://e.com", 11, bytes = 250L * 1024 * 1024))
        assertTrue(removed2.isNotEmpty())
        assertEquals("huge", c.get("huge")!!.id)                    // the new entry is never evicted
    }

    @Test
    fun entryCountLimit() {
        val c = OfflineCatalog()
        repeat(OfflineCatalog.MAX_ENTRIES + 5) { c.add(e("i$it", "https://x.com/$it", it.toLong())) }
        assertEquals(OfflineCatalog.MAX_ENTRIES, c.all.size)
        assertNull(c.get("i0"))
    }

    @Test
    fun autoSaveRules() {
        val c = OfflineCatalog()
        assertTrue(c.addAutoHost("https://news.example.com".removePrefix("https://")))
        assertTrue(c.shouldAutoSave("https://www.example.com/a", 0))
        assertFalse(c.shouldAutoSave("https://other.org/a", 0))
        assertFalse(c.shouldAutoSave("ftp://example.com/a", 0))
        c.add(e("a", "https://www.example.com/a", 1000, auto = true))
        assertFalse(c.shouldAutoSave("https://www.example.com/a", 1000 + OfflineCatalog.AUTO_INTERVAL_MS - 1))
        assertTrue(c.shouldAutoSave("https://www.example.com/a", 1000 + OfflineCatalog.AUTO_INTERVAL_MS))
        c.removeAutoHost("example.com")
        assertFalse(c.isAutoHost("https://www.example.com/a"))
    }

    @Test
    fun pendingQueueDrainsAndRoundTrips() {
        val c = OfflineCatalog()
        assertTrue(c.enqueue("https://x.com/1"))
        assertFalse(c.enqueue("javascript:1"))
        c.enqueue("https://x.com/1")
        assertEquals(1, c.pending.size)
        c.add(e("a", "https://x.com/1", 5))                          // saving removes it from the queue
        assertTrue(c.pending.isEmpty())
        c.enqueue("https://y.com/2")
        c.addAutoHost("y.com")
        val back = OfflineCatalog.fromJson(c.toJson())
        assertEquals(c.pending, back.pending)
        assertEquals(listOf("y.com"), back.autoHosts)
        assertEquals(c.all, back.all)
        assertEquals(listOf("https://y.com/2"), c.drainPending())
        assertTrue(c.pending.isEmpty())
    }

    @Test
    fun fromJsonRejectsPathTraversal() {
        val json = """{"entries":[{"id":"a","url":"https://x.com","file":"../../etc/passwd","savedAt":1,"bytes":1},
            {"id":"b","url":"https://x.com","file":"ok.mht","savedAt":1,"bytes":1},{"id":"c","url":"file:///x","file":"c.mht"}]}"""
        assertEquals(listOf("b"), OfflineCatalog.fromJson(json).all.map { it.id })
        assertTrue(OfflineCatalog.fromJson("junk").all.isEmpty())
    }

    @Test
    fun swipeRecognition() {
        val min = 100f
        assertEquals(GestureKind.SwipeLeft, GestureRecognizer.swipe(-200f, 20f, 200, min))
        assertEquals(GestureKind.SwipeRight, GestureRecognizer.swipe(200f, -30f, 200, min))
        assertEquals(GestureKind.SwipeDown, GestureRecognizer.swipe(10f, 220f, 300, min))
        assertEquals(GestureKind.SwipeUp, GestureRecognizer.swipe(10f, -220f, 300, min))
        assertNull(GestureRecognizer.swipe(150f, 140f, 200, min))     // diagonal
        assertNull(GestureRecognizer.swipe(50f, 0f, 200, min))        // too short
        assertNull(GestureRecognizer.swipe(300f, 0f, 2000, min))      // too slow: a drag, not a swipe
        assertNull(GestureRecognizer.swipe(300f, 0f, 0, min))
    }

    @Test
    fun doubleTap() {
        assertTrue(GestureRecognizer.isDoubleTap(1000, 1250, 5f, 5f, 40f))
        assertFalse(GestureRecognizer.isDoubleTap(1000, 1400, 0f, 0f, 40f))
        assertFalse(GestureRecognizer.isDoubleTap(1000, 1100, 50f, 50f, 40f))
        assertFalse(GestureRecognizer.isDoubleTap(1000, 900, 0f, 0f, 40f))
    }

    @Test
    fun gestureConfig() {
        val d = GestureConfig.DEFAULT
        assertEquals(GestureAction.NewTab, d.actionFor(GestureKind.SwipeDown))
        assertEquals(GestureAction.CloseTab, d.actionFor(GestureKind.DoubleTap))
        val custom = d.with(GestureKind.SwipeUp, GestureAction.Reload)
        assertEquals(custom, GestureConfig.fromJson(custom.toJson()))
        assertEquals(GestureAction.None, custom.copy(enabled = false).actionFor(GestureKind.SwipeUp))
        val bad = GestureConfig.fromJson("""{"enabled":true,"bindings":{"SwipeUp":"Explode"}}""")
        assertEquals(GestureAction.ShowTabs, bad.actionFor(GestureKind.SwipeUp))   // unknown action -> default
        assertEquals(d, GestureConfig.fromJson("junk"))
    }

    @Test
    fun splitLayout() {
        assertFalse(SplitLayout.OFF.active)
        assertFalse(SplitLayout().open(3, 3).active)
        val s = SplitLayout().open(1, 2).withRatio(0.95f)
        assertTrue(s.active)
        assertTrue(kotlin.math.abs(SplitLayout.MAX_RATIO - s.ratio) < 1e-4f)
        val sw = s.swap()
        assertEquals(2L, sw.primaryId)
        assertTrue(kotlin.math.abs(SplitLayout.MIN_RATIO - sw.ratio) < 1e-4f)
        assertEquals(SplitOrientation.TopBottom, s.toggleOrientation().orientation)
        assertEquals(2L, s.otherOf(1))
        assertEquals(1L, s.otherOf(2))
        assertNull(s.otherOf(9))
        val closed = s.toggleOrientation().onTabClosed(2)
        assertFalse(closed.active)
        assertEquals(SplitOrientation.TopBottom, closed.orientation)
        assertEquals(s, s.onTabClosed(9))
    }
}
