package com.dmmstudio.dmu.core

/**
 * Tracker/ad host blocklist: built-in + imported lists + policy hosts.
 * Immutable snapshots behind @Volatile references, so it is safe to call
 * from WebView's IO threads while the UI thread imports a list.
 */
class HostFilter(
    private val policyHosts: Set<String> = emptySet(),
    imported: Set<String> = emptySet(),
) {
    @Volatile
    private var importedHosts: Set<String> = imported

    val hostCount: Int get() = (DEFAULT_HOSTS + importedHosts + policyHosts).size

    val importedCount: Int get() = importedHosts.size

    /** Policy hosts are always blocked; trackers only when [trackersEnabled]. */
    fun isBlocked(host: String, trackersEnabled: Boolean): Boolean {
        if (host.isEmpty()) return false
        if (UrlUtils.hostInSet(host, policyHosts)) return true
        if (!trackersEnabled) return false
        return UrlUtils.hostInSet(host, DEFAULT_HOSTS) || UrlUtils.hostInSet(host, importedHosts)
    }

    fun importedSnapshot(): Set<String> = importedHosts

    sealed interface ImportResult {
        data class Ok(val hosts: Set<String>) : ImportResult
        data class Error(val message: String) : ImportResult
    }

    /** Replaces or merges the imported list; the caller persists [ImportResult.Ok.hosts]. */
    fun import(text: String, merge: Boolean): ImportResult {
        val parsed = parseList(text)
        if (parsed is ImportResult.Error) return parsed
        val hosts = (parsed as ImportResult.Ok).hosts
        val result = if (merge) importedHosts + hosts else hosts
        if (result.size > MAX_HOSTS) return ImportResult.Error("Перевищено ліміт 50 000 доменів.")
        importedHosts = result
        return ImportResult.Ok(result)
    }

    companion object {
        const val MAX_BYTES = 2 * 1024 * 1024
        const val MAX_HOSTS = 50_000

        private val hostnamePattern = Regex(
            "^(?=.{1,253}$)(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\\.)+[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$"
        )
        private val harmlessOptions = setOf("", "third-party", "3p", "important", "all")
        private val whitespace = Regex("\\s+")

        val DEFAULT_HOSTS: Set<String> = setOf(
            "doubleclick.net", "googlesyndication.com", "google-analytics.com",
            "googletagmanager.com", "adservice.google.com", "scorecardresearch.com",
            "connect.facebook.net", "facebook.net", "hotjar.com", "mixpanel.com",
            "segment.io", "taboola.com", "outbrain.com", "adnxs.com",
            "criteo.com", "quantserve.com", "amazon-adsystem.com",
            "googleadservices.com", "googletagservices.com", "2mdn.net", "adsrvr.org",
            "rubiconproject.com", "pubmatic.com", "openx.net", "casalemedia.com",
            "smartadserver.com", "moatads.com", "adform.net", "bluekai.com", "krxd.net",
            "demdex.net", "everesttech.net", "omtrdc.net", "2o7.net", "serving-sys.com",
            "advertising.com", "adsymptotic.com", "tapad.com", "liadm.com", "agkn.com",
            "fullstory.com", "mouseflow.com", "crazyegg.com", "luckyorange.com", "clarity.ms",
            "bat.bing.com", "ads.linkedin.com", "px.ads.linkedin.com", "ads-twitter.com",
            "analytics.twitter.com", "analytics.tiktok.com", "ads.yahoo.com", "analytics.yahoo.com",
            "mc.yandex.ru", "mc.yandex.com", "an.yandex.ru", "counter.yadro.ru", "top.mail.ru",
            "chartbeat.net", "hotjar.io", "amplitude.com", "branch.io", "appsflyer.com",
            "adjust.com", "kochava.com",
        )

        fun isValidHostname(hostname: String): Boolean = hostnamePattern.matches(hostname)

        /**
         * One list line -> hosts. Supports plain hostnames, hosts-file lines and Adblock
         * `||domain^`. Path rules, type options, exceptions (@@) and cosmetic filters are ignored
         * because a host list cannot express them exactly.
         */
        fun parseHostLine(line: String): List<String> {
            val rule = line.trim()
            if (rule.startsWith("||")) {
                if ("##" in rule || "#@#" in rule || "#?#" in rule) return emptyList()
                var body = rule.substring(2)
                var options = ""
                val dollar = body.indexOf('$')
                if (dollar >= 0) {
                    options = body.substring(dollar + 1)
                    body = body.substring(0, dollar)
                }
                if (options.lowercase() !in harmlessOptions) return emptyList()
                if (body.endsWith("^")) body = body.dropLast(1)
                if ('/' in body || '*' in body || '^' in body || ':' in body) return emptyList()
                val host = UrlUtils.normalizeHost(body)
                return if (isValidHostname(host)) listOf(host) else emptyList()
            }
            if (rule.startsWith("!") || rule.startsWith("[") || rule.startsWith("@@")) return emptyList()
            // Cosmetic filters ("example.com##.ad") must not turn into a whole-host block.
            if ("##" in rule || "#@#" in rule || "#?#" in rule) return emptyList()

            val content = line.substringBefore('#').trim()
            if (content.isEmpty()) return emptyList()
            val tokens = content.split(whitespace).filter { it.isNotEmpty() }
            if (tokens.isEmpty()) return emptyList()

            val firstHost = if (tokens.size > 1 && UrlUtils.isIpAddress(tokens.first())) 1 else 0
            return tokens.drop(firstHost).map(UrlUtils::normalizeHost).filter(::isValidHostname)
        }

        fun parseList(text: String): ImportResult {
            if (text.length > MAX_BYTES) return ImportResult.Error("Файл перевищує ліміт 2 МБ.")
            val hosts = LinkedHashSet<String>()
            for (line in text.lineSequence()) {
                hosts += parseHostLine(line)
                if (hosts.size > MAX_HOSTS) return ImportResult.Error("Перевищено ліміт 50 000 доменів.")
            }
            if (hosts.isEmpty()) return ImportResult.Error("У файлі не знайдено коректних доменів.")
            return ImportResult.Ok(hosts)
        }
    }
}
