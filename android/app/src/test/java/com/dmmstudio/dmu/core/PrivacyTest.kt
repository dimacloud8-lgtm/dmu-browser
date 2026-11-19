package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class PrivacyTest {
    @Test
    fun siteOfHandlesCountrySuffixes() {
        assertEquals("example.com", SiteUtils.siteOf("a.b.Example.com"))
        assertEquals("bbc.co.uk", SiteUtils.siteOf("news.bbc.co.uk"))
        assertEquals("example.com.ua", SiteUtils.siteOf("www.example.com.ua"))
        assertEquals("192.168.0.1", SiteUtils.siteOf("192.168.0.1"))
        assertEquals("localhost", SiteUtils.siteOf("localhost"))
        assertTrue(SiteUtils.isThirdParty("shop.example.com", "cdn.tracker.net"))
        assertFalse(SiteUtils.isThirdParty("shop.example.com", "img.example.com"))
        assertFalse(SiteUtils.isThirdParty("", "x.com"))
    }

    @Test
    fun classifierSeparatesAdsFromTrackers() {
        assertEquals(BlockKind.Ad, HostClassifier.classify("securepubads.g.doubleclick.net"))
        assertEquals(BlockKind.Tracker, HostClassifier.classify("www.google-analytics.com"))
    }

    @Test
    fun statsAggregateByDayMonthAndSite() {
        val s = PrivacyStats()
        s.recordBlocked("2026-11-17", "a.com", BlockKind.Ad)
        s.recordBlocked("2026-11-17", "a.com", BlockKind.Tracker)
        s.recordBlocked("2026-11-18", "b.com", BlockKind.Tracker)
        s.recordBlocked("2026-10-31", "a.com", BlockKind.Policy)
        s.recordCookie("2026-11-18", "b.com", "x.tracker.net")
        s.recordCookie("2026-11-18", "b.com", "y.tracker.net")
        s.recordFingerprint("2026-11-18", "b.com")
        s.recordPage("2026-11-18", "b.com", secure = false)

        assertEquals(1, s.totals("2026-11-18").trackers)
        assertEquals(3, s.totalsFor("2026-11").blocked)
        assertEquals(1, s.totalsFor("2026-10").policy)
        assertEquals(4, s.totalsFor("2026").blocked)
        assertEquals(2, s.totalsFor("2026-11").cookies)
        val top = s.topSites("2026-11", 5)
        assertEquals("b.com", top.first().site) // 1 blocked + 2 cookies outranks a.com's 2 blocked
        assertTrue("tracker.net" in top.first().thirdParties)
        val range = s.lastDays("2026-11-18", 3)
        assertEquals(listOf("2026-11-16", "2026-11-17", "2026-11-18"), range.map { it.first })
        assertEquals(2, range[1].second.blocked)
        assertEquals(1, s.siteSummary("b.com", "2026-11-01")!!.counts.insecurePages)
        assertNull(s.siteSummary("zzz.com", "2026-01-01"))
    }

    @Test
    fun statsRoundTripAndPrune() {
        val s = PrivacyStats()
        s.recordBlocked("2025-01-01", "old.com", BlockKind.Ad)
        s.recordBlocked("2026-09-01", "mid.com", BlockKind.Ad)
        s.recordBlocked("2026-11-18", "new.com", BlockKind.Ad)
        s.prune("2026-11-18")
        assertEquals(0, s.totalsFor("2025").blocked)           // beyond 400 days
        assertEquals(1, s.totalsFor("2026-09").blocked)         // totals kept...
        assertTrue(s.topSites("2026-09", 5).isEmpty())          // ...but per-site detail dropped after 62 days
        val restored = PrivacyStats.fromJson(s.toJson())
        assertEquals(1, restored.totalsFor("2026-11").ads)
        assertEquals("new.com", restored.topSites("2026-11", 1).single().site)
        // hostile / broken input never throws
        assertEquals(0, PrivacyStats.fromJson("not json").totalsFor("2026").blocked)
        assertEquals(0, PrivacyStats.fromJson("""{"days":{"../x":{"t":[1]},"2026-01-01":5}}""").totalsFor("").blocked)
    }

    @Test
    fun statsCapsSitesPerDay() {
        val s = PrivacyStats()
        repeat(PrivacyStats.MAX_SITES_PER_DAY + 20) { s.recordBlocked("2026-11-18", "site$it.com", BlockKind.Ad) }
        assertEquals(PrivacyStats.MAX_SITES_PER_DAY + 20, s.totals("2026-11-18").ads) // totals stay exact
        assertEquals(PrivacyStats.MAX_SITES_PER_DAY, s.topSites("2026-11-18", 1000).size)
    }

    @Test
    fun scoreExplainsEveryDeduction() {
        val clean = PrivacyScoring.compute(SiteSignals(secure = true))
        assertEquals(100, clean.value); assertEquals(Grade.A, clean.grade); assertTrue(clean.reasons.isEmpty())
        val bad = PrivacyScoring.compute(SiteSignals(false, 30, 30, 20, 10, 5, 3))
        assertEquals(0, bad.value) // 100 - 105 deductions, clamped
        assertEquals(Grade.F, bad.grade)
        assertEquals(6, bad.reasons.size)
        assertEquals(Grade.B, PrivacyScoring.compute(SiteSignals(true, thirdPartyHosts = 6, thirdPartyCookies = 2)).grade)
    }

    @Test
    fun ledgerRevokesIdleAndExpiredPermissions() {
        val day = PermissionLedger.DAY_MS
        val l = PermissionLedger()
        val allowed = mapOf("https://a.com" to mapOf("camera" to true, "location" to true, "microphone" to false))
        l.onGranted("https://a.com", "camera", 0L)
        l.onGranted("https://a.com", "location", 0L, expiresAt = 3_600_000L)
        assertEquals(listOf("https://a.com" to "location"), l.due(10 * day, 30, allowed)) // expired temporary grant
        l.touch("https://a.com", "camera", 20 * day)
        assertTrue(l.due(40 * day, 30, mapOf("https://a.com" to mapOf("camera" to true))).isEmpty()) // used 20 days ago
        assertEquals(1, l.due(51 * day, 30, mapOf("https://a.com" to mapOf("camera" to true))).size)  // idle > 30 days
        assertTrue(l.due(999 * day, 0, mapOf("https://a.com" to mapOf("camera" to true))).isEmpty())   // auto-revoke disabled
    }

    @Test
    fun ledgerSeedsLegacyRulesAndRoundTrips() {
        val l = PermissionLedger()
        val allowed = mapOf("https://old.com" to mapOf("camera" to true))
        l.seedMissing(allowed, 1000L)
        assertNotNull(l.entry("https://old.com", "camera"))
        assertTrue(l.due(1000L + 5, 30, allowed).isEmpty()) // never revoked retroactively
        val copy = PermissionLedger.fromJson(l.toJson())
        assertEquals(l.entry("https://old.com", "camera"), copy.entry("https://old.com", "camera"))
        assertNull(PermissionLedger.fromJson("""{"bad":[1,2,3],"x|y":"z"}""").entry("bad", ""))
    }

    @Test
    fun passwordStrength() {
        assertEquals(Strength.VeryWeak, PasswordAudit.strength("password"))
        assertEquals(Strength.VeryWeak, PasswordAudit.strength("aaaaaaaaaa"))
        assertTrue(PasswordAudit.strength("abcd1234") <= Strength.Weak)
        assertTrue(PasswordAudit.strength("k9#Vm2!qLx7@Pz4w") >= Strength.Strong)
        assertEquals(Strength.VeryWeak, PasswordAudit.strength(""))
    }

    @Test
    fun auditFindsReuseWeakEmptyAndOld() {
        val now = 2_000_000_000_000L
        val fresh = now - 1000
        val e = listOf(
            AuditEntry(1, "a.com", "u", "Sh4red!Passw0rd#x", fresh),
            AuditEntry(2, "b.com", "u", "Sh4red!Passw0rd#x", fresh),
            AuditEntry(3, "c.com", "u", "123456", fresh),
            AuditEntry(4, "d.com", "u", "", fresh),
            AuditEntry(5, "e.com", "u", "Zq8!vN3#mK1@xT6w", now - 400 * PermissionLedger.DAY_MS),
            AuditEntry(6, "a.com", "other", "Sh4red!Passw0rd#x", fresh), // same site twice is not "reuse across sites"
        )
        val r = AuditReportFixture.run(e, now)
        assertEquals(1, r.reused.size)
        assertEquals(listOf("a.com", "a.com", "b.com"), r.reused.single().map { it.host })
        assertEquals(listOf(3L), r.weak.map { it.id })
        assertEquals(listOf(4L), r.empty.map { it.id })
        assertEquals(listOf(5L), r.old.map { it.id })
    }

    @Test
    fun qrClassification() {
        assertTrue(QrContent.classify(" https://example.com/a?b=1 ") is QrContent.Link)
        val http = QrContent.classify("http://example.com") as QrContent.Link
        assertTrue(http.insecure)
        assertTrue(QrContent.classify("javascript:alert(1)") is QrContent.Unsafe)
        assertTrue(QrContent.classify("DATA:text/html,<script>") is QrContent.Unsafe)
        assertTrue(QrContent.classify("file:///etc/passwd") is QrContent.Unsafe)
        assertTrue(QrContent.classify("hello world") is QrContent.Text)
        assertTrue(QrContent.classify("https://exa mple.com") is QrContent.Text) // whitespace: not a link
        assertTrue(QrContent.classify("WIFI:S:net;T:WPA;P:pw;;") is QrContent.Text)
        assertEquals(QrContent.MAX_LENGTH, QrContent.classify("x".repeat(10_000)).text.length)
    }
}

private object AuditReportFixture {
    fun run(e: List<AuditEntry>, now: Long) = PasswordAudit.audit(e, now)
}
