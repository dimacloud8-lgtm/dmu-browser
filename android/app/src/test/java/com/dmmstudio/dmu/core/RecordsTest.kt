package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class RecordsTest {
    @Test fun upsertMovesToFrontKeepsTitleAndCaps() {
        val l = UrlRecordList(3)
        l.upsert("https://a", "A", 1); l.upsert("https://b", "B", 2); l.upsert("https://c", "C", 3)
        l.upsert("https://a", "", 4)
        assertEquals(listOf("https://a", "https://c", "https://b"), l.records.map { it.url })
        assertEquals("A", l.records.first().title)
        l.upsert("https://d", "D", 5)
        assertEquals(3, l.records.size); assertFalse(l.contains("https://b"))
    }

    @Test fun searchRemoveRange() {
        val l = UrlRecordList(10)
        l.upsert("https://x.example/cats", "Cute cats", 100); l.upsert("https://y.example", "Dogs", 200)
        assertEquals(1, l.search("cats cute").size)
        assertEquals(1, l.countBetween(0, 150))
        assertEquals(1, l.removeBetween(0, 150)); assertEquals(1, l.records.size)
        assertEquals(1, l.removeUrls(setOf("https://y.example"))); assertTrue(l.records.isEmpty())
    }

    @Test fun jsonRoundTripAndCorruption() {
        val l = UrlRecordList(10).apply { upsert("https://a", "Привіт", 1); upsert("https://b", "B", 2) }
        val back = UrlRecordList.fromJson(l.toJson(), 10)
        assertEquals(l.records, back.records)
        assertTrue(UrlRecordList.fromJson("{broken", 10).records.isEmpty())
        assertEquals(1, UrlRecordList.fromJson("""[{"url":"https://ok","time":1},{"title":"no url"},5]""", 10).records.size)
    }

    @Test fun permissions() {
        val r = PermissionRules()
        r.set("https://a.example", "camera", true); r.set("https://a.example", "screen", true); r.set("https://a.example", "screen", false)
        assertEquals(true, r.get("https://a.example", "camera"))
        assertEquals(false, r.get("https://a.example", "screen"))
        val back = PermissionRules.fromJson(r.toJson())
        assertEquals(r.rules, back.rules)
        r.revoke("https://a.example", "camera"); r.revoke("https://a.example", "screen")
        assertTrue(r.rules.isEmpty()); assertNull(r.get("https://a.example", "camera"))
        assertEquals("https://a.example:8443", PermissionRules.originOf("https://A.example:8443/x"))
        assertNull(PermissionRules.originOf("about:blank"))
        assertTrue(PermissionRules.fromJson("garbage").rules.isEmpty())
    }

    @Test fun settingsToleratesGarbage() {
        val s = Settings.fromJson("""{"httpsOnly":"x","sleepAfterMinutes":999,"themeMode":"neon","accentColor":"red","searchEngine":"http://x/{query}","homepage":"javascript:1"}""")
        assertTrue(s.httpsOnly); assertEquals(240, s.sleepAfterMinutes); assertEquals("system", s.themeMode)
        assertEquals("#2f6df6", s.accentColor); assertEquals(UrlUtils.DEFAULT_SEARCH_TEMPLATE, s.searchEngine); assertEquals("", s.homepage)
        val custom = Settings(httpsExceptions = listOf("Old.Example"), textZoom = 130)
        assertEquals(custom.copy(httpsExceptions = listOf("old.example")), Settings.fromJson(custom.toJson()))
    }
}
