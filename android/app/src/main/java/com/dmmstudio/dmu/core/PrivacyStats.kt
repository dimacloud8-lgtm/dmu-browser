package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asInt
import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asObject
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneId
import java.util.TreeMap

enum class BlockKind { Ad, Tracker, Policy }

/** Splits blocked hosts into advertising and tracking/analytics (policy blocks are classified by the caller). */
object HostClassifier {
    private val adHosts = setOf(
        "doubleclick.net", "googlesyndication.com", "googleadservices.com", "googletagservices.com", "adservice.google.com",
        "2mdn.net", "adnxs.com", "adsrvr.org", "rubiconproject.com", "pubmatic.com", "openx.net", "casalemedia.com",
        "smartadserver.com", "moatads.com", "adform.net", "criteo.com", "taboola.com", "outbrain.com", "amazon-adsystem.com",
        "advertising.com", "serving-sys.com", "ads.linkedin.com", "ads-twitter.com", "ads.yahoo.com", "an.yandex.ru",
        "adsymptotic.com", "tapad.com", "everesttech.net", "bluekai.com",
    )

    fun classify(rawHost: String): BlockKind =
        if (UrlUtils.hostInSet(UrlUtils.normalizeHost(rawHost), adHosts)) BlockKind.Ad else BlockKind.Tracker
}

/** Counters for one day or one site. Mutable on purpose: the store updates them in place. */
class Counts(
    var ads: Int = 0, var trackers: Int = 0, var policy: Int = 0, var cookies: Int = 0,
    var fingerprint: Int = 0, var pages: Int = 0, var insecurePages: Int = 0,
) {
    val blocked: Int get() = ads + trackers + policy

    fun add(o: Counts) {
        ads += o.ads; trackers += o.trackers; policy += o.policy; cookies += o.cookies
        fingerprint += o.fingerprint; pages += o.pages; insecurePages += o.insecurePages
    }

    internal fun toList(): List<Int> = listOf(ads, trackers, policy, cookies, fingerprint, pages, insecurePages)

    companion object {
        internal fun from(list: List<Any?>?): Counts {
            fun at(i: Int) = (list?.getOrNull(i)).asInt().coerceIn(0, 1_000_000_000)
            return Counts(at(0), at(1), at(2), at(3), at(4), at(5), at(6))
        }
    }
}

class SiteSummary(val site: String, val counts: Counts, val thirdParties: Set<String>)

/**
 * Daily privacy statistics: totals per day and per site. Months and ranges are computed from days.
 * Not thread-safe; the repository serialises access. Bounded: 400 days of totals, 62 days of per-site detail.
 */
class PrivacyStats {
    private class SiteDay(val counts: Counts = Counts(), val thirdParties: MutableSet<String> = LinkedHashSet())
    private class DayData(val totals: Counts = Counts(), val sites: MutableMap<String, SiteDay> = LinkedHashMap())

    private val days = TreeMap<String, DayData>()

    private fun day(day: String) = days.getOrPut(day) { DayData() }

    private fun site(day: String, site: String): SiteDay? {
        val d = day(day)
        d.sites[site]?.let { return it }
        if (d.sites.size >= MAX_SITES_PER_DAY || site.isEmpty()) return null
        return SiteDay().also { d.sites[site] = it }
    }

    private inline fun bump(day: String, site: String, update: (Counts) -> Unit) {
        update(day(day).totals)
        site(day, site)?.let { update(it.counts) }
    }

    fun recordBlocked(day: String, site: String, kind: BlockKind) = bump(day, site) {
        when (kind) {
            BlockKind.Ad -> it.ads++
            BlockKind.Tracker -> it.trackers++
            BlockKind.Policy -> it.policy++
        }
    }

    /** A third-party host was contacted by the page (blocked or not). */
    fun recordThirdParty(day: String, site: String, host: String) {
        val s = site(day, site) ?: return
        if (s.thirdParties.size < MAX_THIRD_PARTIES) s.thirdParties += SiteUtils.siteOf(host)
    }

    /** A third-party request carried (or set) cookies. */
    fun recordCookie(day: String, site: String, host: String) {
        bump(day, site) { it.cookies++ }
        recordThirdParty(day, site, host)
    }

    fun recordFingerprint(day: String, site: String) = bump(day, site) { it.fingerprint++ }

    fun recordPage(day: String, site: String, secure: Boolean) = bump(day, site) {
        it.pages++
        if (!secure) it.insecurePages++
    }

    fun totals(day: String): Counts = days[day]?.totals?.let { Counts().apply { add(it) } } ?: Counts()

    /** [prefix] is a day ("2026-11-18") or a month ("2026-11"). */
    fun totalsFor(prefix: String): Counts = Counts().also { sum -> forPrefix(prefix) { sum.add(it.totals) } }

    /** Totals for the last [count] days ending at [endDay] (oldest first), including empty days. */
    fun lastDays(endDay: String, count: Int): List<Pair<String, Counts>> {
        val end = LocalDate.parse(endDay)
        return (count - 1 downTo 0).map { back ->
            val key = end.minusDays(back.toLong()).toString()
            key to totals(key)
        }
    }

    fun topSites(prefix: String, limit: Int): List<SiteSummary> {
        val merged = LinkedHashMap<String, Pair<Counts, MutableSet<String>>>()
        forPrefix(prefix) { d ->
            for ((name, s) in d.sites) {
                val entry = merged.getOrPut(name) { Counts() to LinkedHashSet() }
                entry.first.add(s.counts)
                entry.second += s.thirdParties
            }
        }
        return merged.map { (name, v) -> SiteSummary(name, v.first, v.second) }
            .sortedWith(compareByDescending<SiteSummary> { it.counts.blocked + it.counts.cookies }.thenBy { it.site })
            .take(limit)
    }

    /** Aggregate of one site over all days with detail whose key is >= [sinceDay]. */
    fun siteSummary(site: String, sinceDay: String): SiteSummary? {
        val counts = Counts()
        val parties = LinkedHashSet<String>()
        var found = false
        for (d in days.tailMap(sinceDay, true).values) {
            val s = d.sites[site] ?: continue
            counts.add(s.counts); parties += s.thirdParties; found = true
        }
        return if (found) SiteSummary(site, counts, parties) else null
    }

    fun clear() = days.clear()

    /** Drops data outside the retention window. */
    fun prune(today: String) {
        val date = LocalDate.parse(today)
        val keepTotals = date.minusDays(RETAIN_DAYS.toLong()).toString()
        val keepDetail = date.minusDays(DETAIL_DAYS.toLong()).toString()
        days.headMap(keepTotals, false).clear()
        for (d in days.headMap(keepDetail, false).values) d.sites.clear()
    }

    private inline fun forPrefix(prefix: String, action: (DayData) -> Unit) {
        for ((key, d) in days.tailMap(prefix, true)) {
            if (!key.startsWith(prefix)) break
            action(d)
        }
    }

    fun toJson(): String = Json.stringify(
        linkedMapOf(
            "v" to 1,
            "days" to days.mapValuesTo(LinkedHashMap<String, Any?>()) { (_, d) ->
                linkedMapOf(
                    "t" to d.totals.toList(),
                    "s" to d.sites.mapValuesTo(LinkedHashMap<String, Any?>()) { (_, s) ->
                        linkedMapOf("c" to s.counts.toList(), "p" to s.thirdParties.toList())
                    },
                )
            },
        )
    )

    companion object {
        const val RETAIN_DAYS = 400
        const val DETAIL_DAYS = 62
        const val MAX_SITES_PER_DAY = 60
        const val MAX_THIRD_PARTIES = 40
        private val dayPattern = Regex("^\\d{4}-\\d{2}-\\d{2}$")

        fun dayOf(millis: Long, zone: ZoneId = ZoneId.systemDefault()): String =
            Instant.ofEpochMilli(millis).atZone(zone).toLocalDate().toString()

        /** Tolerant load: anything malformed is skipped. */
        fun fromJson(json: String): PrivacyStats {
            val stats = PrivacyStats()
            val root = Json.parseOrNull(json).asObject() ?: return stats
            val rawDays = root["days"].asObject() ?: return stats
            for ((key, value) in rawDays) {
                if (!dayPattern.matches(key)) continue
                val o = value.asObject() ?: continue
                val data = DayData(Counts.from(o["t"].asList()))
                for ((name, sv) in o["s"].asObject().orEmpty()) {
                    if (data.sites.size >= MAX_SITES_PER_DAY) break
                    val so = sv.asObject() ?: continue
                    val parties = so["p"].asList().orEmpty().mapNotNull { it as? String }.take(MAX_THIRD_PARTIES)
                    data.sites[name] = SiteDay(Counts.from(so["c"].asList()), parties.toMutableSet())
                }
                stats.days[key] = data
            }
            return stats
        }
    }
}
