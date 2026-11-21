package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.security.SecureRandom

class CloudSyncTest {
    private val day = 24L * 3600 * 1000
    private val now = 1_800_000_000_000L
    private val fast = SyncEnvelope.MIN_ITERATIONS

    private fun rec(url: String, time: Long, title: String = "t") = UrlRecord(url, title, time)
    private fun local(
        bookmarks: List<UrlRecord> = emptyList(), history: List<UrlRecord> = emptyList(),
        tabs: List<SyncTab> = emptyList(), settings: Settings = Settings(),
    ) = SyncLocal(bookmarks, history, tabs, settings)

    // ---------- envelope ----------

    @Test
    fun envelopeRoundTripAndWrongPassphrase() {
        val text = SyncEnvelope.seal("""{"a":1}""", "correct horse", SecureRandom(), fast)
        val ok = SyncEnvelope.open(text, "correct horse")
        assertTrue(ok is SyncOpen.Ok && ok.plain == """{"a":1}""")
        assertTrue(SyncEnvelope.open(text, "wrong passphrase") is SyncOpen.WrongPassphrase)
        assertFalse(text.contains("\"a\""))
    }

    @Test
    fun envelopeUsesFreshSaltAndIv() {
        val a = SyncEnvelope.seal("x", "passphrase1", SecureRandom(), fast)
        val b = SyncEnvelope.seal("x", "passphrase1", SecureRandom(), fast)
        assertTrue(a != b)
    }

    @Test
    fun envelopeDetectsTamperingAndBadInput() {
        val text = SyncEnvelope.seal("secret", "passphrase1", SecureRandom(), fast)
        val tampered = text.replace("\"ct\":\"", "\"ct\":\"AAAA")
        assertTrue(SyncEnvelope.open(tampered, "passphrase1") is SyncOpen.WrongPassphrase || SyncEnvelope.open(tampered, "passphrase1") is SyncOpen.Invalid)
        assertTrue(SyncEnvelope.open("not json", "passphrase1") is SyncOpen.Invalid)
        assertTrue(SyncEnvelope.open("""{"format":"dmu-vault","v":1}""", "passphrase1") is SyncOpen.Invalid)
        assertTrue(SyncEnvelope.open("""{"format":"dmu-sync","v":1,"iter":5,"salt":"","iv":"","ct":""}""", "passphrase1") is SyncOpen.Invalid)
    }

    @Test(expected = IllegalArgumentException::class)
    fun shortPassphraseRejected() {
        SyncEnvelope.seal("x", "short", SecureRandom(), fast)
    }

    // ---------- snapshot parsing ----------

    @Test
    fun snapshotRoundTripKeepsData() {
        val snap = SyncSnapshot(
            listOf(SyncBookmark("https://a.com/", "A", 5), SyncBookmark("https://b.com/", "", 9, deleted = true)),
            listOf(SyncHistoryItem("https://h.com/", "H", 7)),
            mapOf("0123456789abcdef" to SyncDevice("Pixel", 11, listOf(SyncTab("https://t.com/", "T")))),
            SyncSettingsBlock(3, mapOf("themeMode" to "dark")),
        )
        val back = SyncSnapshot.fromJson(snap.toJson())!!
        assertEquals(2, back.bookmarks.size)
        assertTrue(back.bookmarks.first { it.url == "https://b.com/" }.deleted)
        assertEquals("H", back.history.single().title)
        assertEquals("Pixel", back.devices["0123456789abcdef"]!!.name)
        assertEquals("dark", back.settings!!.values["themeMode"])
    }

    @Test
    fun untrustedContentIsFiltered() {
        val json = """{"format":"dmu-sync-data","v":1,
            "bookmarks":[{"url":"javascript:alert(1)","title":"x","time":1},{"url":"file:///etc/passwd","title":"x","time":1},{"url":"https://ok.com/","title":"ok","time":1}],
            "history":[{"url":"data:text/html,hi","time":1}],
            "devices":{"../evil":{"name":"x","time":1,"tabs":[]},"abcdef0123":{"name":"ok","time":1,"tabs":[{"url":"ftp://x/","title":"x"}]}},
            "settings":{"time":1,"values":{"themeMode":"dark","torSocks":"evil:1","aiConsent":true}}}"""
        val snap = SyncSnapshot.fromJson(json)!!
        assertEquals(listOf("https://ok.com/"), snap.bookmarks.map { it.url })
        assertTrue(snap.history.isEmpty())
        assertEquals(setOf("abcdef0123"), snap.devices.keys)
        assertTrue(snap.devices.getValue("abcdef0123").tabs.isEmpty())
        assertEquals(setOf("themeMode"), snap.settings!!.values.keys)
    }

    @Test
    fun wrongFormatReturnsNull() {
        assertNull(SyncSnapshot.fromJson("""{"format":"x","v":1}"""))
        assertNull(SyncSnapshot.fromJson("[]"))
    }

    // ---------- merge ----------

    @Test
    fun mergeIsCommutativeAndIdempotent() {
        val a = SyncSnapshot(
            listOf(SyncBookmark("https://a.com/", "A1", now - 10), SyncBookmark("https://c.com/", "", now - 5, deleted = true)),
            listOf(SyncHistoryItem("https://h.com/", "H", 5)),
            mapOf("0123456789abcdef" to SyncDevice("A", now, emptyList())),
            SyncSettingsBlock(4, mapOf("themeMode" to "dark")),
        )
        val b = SyncSnapshot(
            listOf(SyncBookmark("https://a.com/", "A2", now - 4), SyncBookmark("https://c.com/", "C", now - 8)),
            listOf(SyncHistoryItem("https://h.com/", "H2", 8), SyncHistoryItem("https://z.com/", "Z", 1)),
            mapOf("fedcba9876543210" to SyncDevice("B", now, emptyList())),
            SyncSettingsBlock(4, mapOf("themeMode" to "light")),
        )
        val ab = SyncMerge.merge(a, b, now).toJson()
        val ba = SyncMerge.merge(b, a, now).toJson()
        assertEquals(ab, ba)
        val again = SyncMerge.merge(SyncSnapshot.fromJson(ab)!!, b, now).toJson()
        assertEquals(ab, again)
    }

    @Test
    fun newerBookmarkWinsAndTombstoneBeatsOlderRecord() {
        val merged = SyncMerge.merge(
            SyncSnapshot(listOf(SyncBookmark("https://a.com/", "old", now - 100), SyncBookmark("https://c.com/", "c", now - 50))),
            SyncSnapshot(listOf(SyncBookmark("https://a.com/", "new", now - 90), SyncBookmark("https://c.com/", "", now - 10, deleted = true))),
            now,
        )
        assertEquals("new", merged.bookmarks.first { it.url == "https://a.com/" }.title)
        assertTrue(merged.bookmarks.first { it.url == "https://c.com/" }.deleted)
    }

    @Test
    fun readdedBookmarkBeatsOlderTombstone() {
        val merged = SyncMerge.merge(
            SyncSnapshot(listOf(SyncBookmark("https://a.com/", "", now - 50, deleted = true))),
            SyncSnapshot(listOf(SyncBookmark("https://a.com/", "back", now - 40))),
            now,
        )
        assertFalse(merged.bookmarks.single().deleted)
    }

    @Test
    fun oldTombstonesAndStaleDevicesArePruned() {
        val merged = SyncMerge.merge(
            SyncSnapshot(
                listOf(SyncBookmark("https://a.com/", "", now - 100 * day, deleted = true), SyncBookmark("https://b.com/", "", now - day, deleted = true)),
                devices = mapOf("0123456789abcdef" to SyncDevice("old", now - 70 * day, emptyList()), "fedcba9876543210" to SyncDevice("new", now, emptyList())),
            ),
            SyncSnapshot(), now,
        )
        assertEquals(listOf("https://b.com/"), merged.bookmarks.map { it.url })
        assertEquals(setOf("fedcba9876543210"), merged.devices.keys)
    }

    @Test
    fun historyIsCappedNewestFirst() {
        val items = (1..SyncSnapshot.MAX_HISTORY + 50).map { SyncHistoryItem("https://h.com/$it", "", it.toLong()) }
        val merged = SyncMerge.merge(SyncSnapshot(history = items), SyncSnapshot(), now)
        assertEquals(SyncSnapshot.MAX_HISTORY, merged.history.size)
        assertEquals((SyncSnapshot.MAX_HISTORY + 50).toLong(), merged.history.first().timeMillis)
    }

    @Test
    fun emptyTitleDoesNotEraseKnownTitle() {
        val merged = SyncMerge.merge(
            SyncSnapshot(listOf(SyncBookmark("https://a.com/", "Known", 1))),
            SyncSnapshot(listOf(SyncBookmark("https://a.com/", "", 2))), now,
        )
        assertEquals("Known", merged.bookmarks.single().title)
    }

    // ---------- settings ----------

    @Test
    fun settingsAllowlistExcludesSecretsAndDeviceBoundValues() {
        val keys = SyncSettings.extract(Settings(aiConsent = true, torSocks = "10.0.0.1:9050", ttsVoice = "x")).keys
        for (forbidden in listOf("aiConsent", "aiModel", "torSocks", "ttsVoice", "profiles", "clearDataOnExit", "startBackground", "httpsExceptions")) {
            assertFalse(forbidden, forbidden in keys)
        }
        assertTrue("themeMode" in keys)
    }

    @Test
    fun applyIgnoresForbiddenKeysAndClampsValues() {
        val base = Settings(aiConsent = false, torSocks = "127.0.0.1:9050")
        val applied = SyncSettings.apply(base, mapOf("aiConsent" to true, "torSocks" to "evil:1", "textZoom" to 9999, "themeMode" to "dark", "accentColor" to "bad"))
        assertFalse(applied.aiConsent)
        assertEquals("127.0.0.1:9050", applied.torSocks)
        assertEquals(200, applied.textZoom)
        assertEquals("dark", applied.themeMode)
        assertEquals(base.accentColor, applied.accentColor)
    }

    // ---------- engine ----------

    @Test
    fun firstSyncUploadsLocalDataWhenCloudEmpty() {
        val state = SyncState.create()
        val out = CloudSyncEngine.sync(
            local(listOf(rec("https://a.com/", 5)), listOf(rec("https://h.com/", 6)), listOf(SyncTab("https://t.com/", "T"))),
            null, state, SyncOptions(), now, "Pixel",
        )
        assertEquals(listOf("https://a.com/"), out.toWrite.bookmarks.map { it.url })
        assertEquals(1, out.toWrite.devices.getValue(state.deviceId).tabs.size)
        assertNotNull(out.toWrite.settings)
        assertNull(out.settings)
        assertEquals(setOf("https://a.com/"), out.state.syncedBookmarks)
    }

    @Test
    fun deletionPropagatesBetweenDevices() {
        val a = SyncState.create()
        val b = SyncState.create()
        val opts = SyncOptions(history = false, tabs = false, settings = false)
        // A створює закладку й синхронізується.
        val a1 = CloudSyncEngine.sync(local(listOf(rec("https://x.com/", 100))), null, a, opts, now, "A")
        // B отримує її.
        val b1 = CloudSyncEngine.sync(local(), a1.toWrite, b, opts, now + 1, "B")
        assertEquals(listOf("https://x.com/"), b1.bookmarksLive!!.map { it.url })
        // B видаляє її локально й синхронізується: має з'явитися надгробок.
        val b2 = CloudSyncEngine.sync(local(), b1.toWrite, b1.state, opts, now + 2, "B")
        assertTrue(b2.toWrite.bookmarks.single().deleted)
        // A отримує видалення.
        val a2 = CloudSyncEngine.sync(local(listOf(rec("https://x.com/", 100))), b2.toWrite, a1.state, opts, now + 3, "A")
        assertEquals(setOf("https://x.com/"), a2.bookmarksRemoved)
        assertEquals(1, a2.stats.bookmarksRemoved)
    }

    @Test
    fun clearedHistoryPropagatesAndKeepsNewerEntries() {
        val a = SyncState.create()
        val b = SyncState.create()
        val opts = SyncOptions(bookmarks = false, tabs = false, settings = false)
        val old = rec("https://old.com/", 100)
        val a1 = CloudSyncEngine.sync(local(history = listOf(old)), null, a, opts, now, "A")
        val b1 = CloudSyncEngine.sync(local(history = listOf(old)), a1.toWrite, b, opts, now + 1, "B")
        assertEquals(0L, b1.historyClearedBefore)
        // B очищає історію (мітка в стані) і синхронізується: хмара більше не має старого запису.
        val cleared = b1.state.copy(historyClearedMillis = now + 10)
        val b2 = CloudSyncEngine.sync(local(), b1.toWrite, cleared, opts, now + 11, "B")
        assertEquals(now + 10, b2.toWrite.historyClearedMillis)
        assertTrue(b2.toWrite.history.isEmpty())
        // A отримує мітку: старе слід видалити локально, новіший запис лишається.
        val fresh = rec("https://fresh.com/", now + 20)
        val a2 = CloudSyncEngine.sync(local(history = listOf(old, fresh)), b2.toWrite, a1.state, opts, now + 21, "A")
        assertEquals(now + 10, a2.historyClearedBefore)
        assertEquals(listOf("https://fresh.com/"), a2.historyLive!!.map { it.url })
        assertEquals(now + 10, a2.state.historyClearedMillis)
        // Повторна синхронізація мітку вдруге не застосовує; злиття комутативне.
        val a3 = CloudSyncEngine.sync(local(history = listOf(fresh)), a2.toWrite, a2.state, opts, now + 22, "A")
        assertEquals(0L, a3.historyClearedBefore)
        val x = SyncSnapshot(history = listOf(SyncHistoryItem("https://old.com/", "", 100)))
        val y = SyncSnapshot(historyClearedMillis = 200)
        assertEquals(SyncMerge.merge(x, y, now).history.size, SyncMerge.merge(y, x, now).history.size)
        assertEquals(0, SyncMerge.merge(x, y, now).history.size)
    }

    @Test
    fun clearedMarkerSurvivesJsonAndDisabledHistoryIgnoresIt() {
        val snap = SyncSnapshot(historyClearedMillis = 12345)
        assertEquals(12345L, SyncSnapshot.fromJson(snap.toJson())!!.historyClearedMillis)
        assertEquals(0L, SyncSnapshot.fromJson(SyncSnapshot().toJson())!!.historyClearedMillis)
        assertEquals(77L, SyncState.fromJson(SyncState.create().copy(historyClearedMillis = 77).toJson()).historyClearedMillis)
        val s = SyncState.create().copy(historyClearedMillis = now)
        val off = CloudSyncEngine.sync(local(), SyncSnapshot(historyClearedMillis = now + 5), s, SyncOptions(history = false), now + 6, "A")
        assertEquals(now, off.state.historyClearedMillis)
        assertEquals(0L, off.historyClearedBefore)
    }

    @Test
    fun deletedHistoryPeriodPropagatesOnlyInsideTheRange() {
        val opts = SyncOptions(bookmarks = false, tabs = false, settings = false)
        val a = SyncState.create()
        val b = SyncState.create()
        val inside = rec("https://in.com/", 1_000)
        val outside = rec("https://out.com/", 5_000)
        val a1 = CloudSyncEngine.sync(local(history = listOf(inside, outside)), null, a, opts, now, "A")
        val b1 = CloudSyncEngine.sync(local(history = listOf(inside, outside)), a1.toWrite, b, opts, now + 1, "B")
        assertTrue(b1.historyRangesToApply.isEmpty())
        // B видаляє період 500..2000
        val marked = b1.state.copy(historyRanges = listOf(SyncHistoryRange(500, 2_000, now + 5)))
        val b2 = CloudSyncEngine.sync(local(history = listOf(outside)), b1.toWrite, marked, opts, now + 6, "B")
        assertEquals(listOf("https://out.com/"), b2.toWrite.history.map { it.url })
        // A отримує період і має видалити лише записи всередині нього
        val a2 = CloudSyncEngine.sync(local(history = listOf(inside, outside)), b2.toWrite, a1.state, opts, now + 7, "A")
        assertEquals(listOf(SyncHistoryRange(500, 2_000, now + 5)), a2.historyRangesToApply)
        assertEquals(listOf("https://out.com/"), a2.historyLive!!.map { it.url })
        // повторно не застосовується
        val a3 = CloudSyncEngine.sync(local(history = listOf(outside)), a2.toWrite, a2.state, opts, now + 8, "A")
        assertTrue(a3.historyRangesToApply.isEmpty())
        // запис, відвіданий після видалення (час поза періодом), лишається
        val again = rec("https://in.com/", now + 20)
        val a4 = CloudSyncEngine.sync(local(history = listOf(again)), a3.toWrite, a3.state, opts, now + 21, "A")
        assertEquals(setOf("https://in.com/", "https://out.com/"), a4.toWrite.history.map { it.url }.toSet())
        // давні періоди відкидаються за TTL; JSON переживає запис/читання; сміття відкидається
        val old = SyncSnapshot(historyRanges = listOf(SyncHistoryRange(1, 2, 0)))
        assertTrue(SyncMerge.merge(old, SyncSnapshot(), now).historyRanges.isEmpty())
        val json = SyncSnapshot(historyRanges = listOf(SyncHistoryRange(5, 9, now))).toJson()
        assertEquals(listOf(SyncHistoryRange(5, 9, now)), SyncSnapshot.fromJson(json)!!.historyRanges)
        assertTrue(SyncSnapshot.parseRanges(listOf(mapOf("from" to 9L, "to" to 1L, "at" to 1L), "x")).isEmpty())
        assertEquals(listOf(SyncHistoryRange(5, 9, 3)), SyncState.fromJson(SyncState.create().copy(historyRanges = listOf(SyncHistoryRange(5, 9, 3))).toJson()).historyRanges)
    }

    @Test
    fun localEditAfterSyncIsNotLostWhenRemoteUnchanged() {
        val s = SyncState.create()
        val opts = SyncOptions(history = false, tabs = false, settings = false)
        val first = CloudSyncEngine.sync(local(listOf(rec("https://a.com/", 1))), null, s, opts, now, "A")
        val second = CloudSyncEngine.sync(local(listOf(rec("https://a.com/", 1), rec("https://b.com/", 2))), first.toWrite, first.state, opts, now + 1, "A")
        assertEquals(setOf("https://a.com/", "https://b.com/"), second.toWrite.bookmarks.filter { !it.deleted }.map { it.url }.toSet())
    }

    @Test
    fun disabledCategoriesNeitherSendNorReceive() {
        val remote = SyncSnapshot(
            listOf(SyncBookmark("https://r.com/", "R", 5)), listOf(SyncHistoryItem("https://rh.com/", "", 5)),
            settings = SyncSettingsBlock(99, mapOf("themeMode" to "dark")),
        )
        val out = CloudSyncEngine.sync(
            local(listOf(rec("https://l.com/", 1)), listOf(rec("https://lh.com/", 1))),
            remote, SyncState.create(), SyncOptions(bookmarks = false, history = false, tabs = false, settings = false), now, "A",
        )
        assertNull(out.bookmarksLive); assertNull(out.historyLive); assertNull(out.settings)
        assertEquals(listOf("https://r.com/"), out.toWrite.bookmarks.map { it.url })   // чужі дані збережено, власних не додано
        assertEquals(99L, out.toWrite.settings!!.timeMillis)
    }

    @Test
    fun cloudSettingsWinOnFirstSyncOfNewDevice() {
        val remote = SyncSnapshot(settings = SyncSettingsBlock(50, mapOf("themeMode" to "dark", "textZoom" to 130)))
        val out = CloudSyncEngine.sync(local(), remote, SyncState.create(), SyncOptions(), now, "New")
        assertEquals("dark", out.settings!!.themeMode)
        assertEquals(130, out.settings!!.textZoom)
        assertEquals(50L, out.state.settingsTime)
    }

    @Test
    fun localSettingsChangeWinsAfterFirstSync() {
        val s0 = SyncState.create()
        val first = CloudSyncEngine.sync(local(settings = Settings(themeMode = "light")), null, s0, SyncOptions(), now, "A")
        val second = CloudSyncEngine.sync(local(settings = Settings(themeMode = "dark")), first.toWrite, first.state, SyncOptions(), now + 10, "A")
        assertNull(second.settings)
        assertEquals("dark", second.toWrite.settings!!.values["themeMode"])
    }

    @Test
    fun partialRemoteSettingsFromOtherPlatformDoNotRetriggerApply() {
        val s0 = SyncState.create()
        val first = CloudSyncEngine.sync(local(settings = Settings(themeMode = "dark")), null, s0, SyncOptions(), now, "A")
        // Інша платформа записала новіший блок лише з частиною ключів, значення яких збігаються.
        val remote = SyncSnapshot(settings = SyncSettingsBlock(now + 100, mapOf("themeMode" to "dark")))
        val second = CloudSyncEngine.sync(local(settings = Settings(themeMode = "dark")), remote, first.state, SyncOptions(), now + 200, "A")
        assertNull(second.settings)
        assertFalse(second.stats.settingsApplied)
        val third = CloudSyncEngine.sync(local(settings = Settings(themeMode = "dark")), second.toWrite, second.state, SyncOptions(), now + 300, "A")
        assertNull(third.settings)
    }

    @Test
    fun opensFileWrittenByWindows() {
        // Файл створено Windows-версією (cloud_sync.cpp), фраза "interop-passphrase".
        val file = """{"ct":"dpMAyCO/0lEJ8kD6unc2urGMWorc6L14SXr7eTFlCU5CjSWXeiz7As+rzsVVgofZNzCqFsLYUfBIg3ueUQBJkWDZLMiK8pdIlbXMYCJO2ub7aCtuzZsWBsMTDhdFUletyX28spjtEnpC7MrEm8MTKZNv/vkpc0RW1z7ndKm2VIi6IaYSdIi/nLjiX6dAqGUDU9kQVrOIly2atRyUPSAROOTi+DG66U7ZUyTqgO5LbKOFHTH9D5cpxDH6rL6/FihCa31TWcxCeLmMAF8KaJNknHdX2aLq5UrvZJxPd94qykeIUtmDSNUcR6Pd7+7p+aU2BgPIAAiGg7Blgu8LcuwKYEHy0ICFOHQAn0A=","format":"dmu-sync","iter":100000,"iv":"sxgdFCd4Z0CH5722","kdf":"PBKDF2-HMAC-SHA256","salt":"UlqHa2zs9cjuN9zDF1zH+A==","v":1}"""
        val opened = SyncEnvelope.open(file, "interop-passphrase")
        assertTrue(opened is SyncOpen.Ok)
        val snap = SyncSnapshot.fromJson((opened as SyncOpen.Ok).plain)!!
        assertEquals("Закладка з Windows", snap.bookmarks.single().title)
        assertEquals(1_800_000_000_111L, snap.bookmarks.single().timeMillis)
        assertEquals("light", snap.settings!!.values["themeMode"])
        assertEquals(6, (snap.settings!!.values["downloadParts"] as Number).toInt())
        assertTrue(SyncEnvelope.open(file, "other-passphrase") is SyncOpen.WrongPassphrase)
    }

    @Test
    fun otherDevicesTabsListedWithoutOwn() {
        val me = SyncState.create()
        val remote = SyncSnapshot(
            devices = mapOf(
                "0123456789abcdef" to SyncDevice("Phone", now, listOf(SyncTab("https://t.com/", "T"))),
                "fedcba9876543210" to SyncDevice("Empty", now, emptyList()),
            )
        )
        val out = CloudSyncEngine.sync(local(tabs = listOf(SyncTab("https://mine.com/", "M"))), remote, me, SyncOptions(), now, "Me")
        val others = CloudSyncEngine.otherDevices(out.toWrite, me.deviceId)
        assertEquals(listOf("Phone"), others.map { it.second.name })
    }

    // ---------- state / config ----------

    @Test
    fun stateAndConfigRoundTrip() {
        val st = SyncState("0123456789abcdef", setOf("https://a.com/"), listOf(SyncBookmark("https://b.com/", "", 7, true)), "h", 5, 9)
        val back = SyncState.fromJson(st.toJson())
        assertEquals("0123456789abcdef", back.deviceId)
        assertEquals(setOf("https://a.com/"), back.syncedBookmarks)
        assertEquals(7L, back.tombstones.single().timeMillis)
        assertTrue(SyncState.fromJson("garbage").deviceId.length == 16)

        val cfg = SyncConfig(true, "content://x", SyncOptions(history = false), auto = false, intervalMinutes = 30)
        val c2 = SyncConfig.fromJson(cfg.toJson())
        assertTrue(c2.enabled); assertFalse(c2.auto); assertFalse(c2.options.history); assertEquals(30, c2.intervalMinutes)
        assertEquals(SyncConfig.MIN_INTERVAL, SyncConfig(intervalMinutes = 1).copy().intervalMinutes)
    }

    @Test
    fun applySyncMergesWithoutDroppingNewLocalRecords() {
        val list = UrlRecordList(10, listOf(rec("https://keep.com/", 50), rec("https://old.com/", 1), rec("https://gone.com/", 2)))
        list.applySync(listOf(rec("https://old.com/", 9, "new"), rec("https://fresh.com/", 8)), setOf("https://gone.com/"))
        assertEquals(listOf("https://keep.com/", "https://old.com/", "https://fresh.com/"), list.records.map { it.url })
        assertEquals("new", list.records.first { it.url == "https://old.com/" }.title)
    }
}
