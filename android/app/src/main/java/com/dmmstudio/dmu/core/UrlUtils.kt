package com.dmmstudio.dmu.core

import java.net.IDN

/** Minimal URL model for http(s) logic; no android.* dependency so it is unit-testable on the JVM. */
data class ParsedUrl(
    val scheme: String,
    val host: String,
    val port: Int?,
    val userInfo: String?,
    val rest: String,
) {
    val isHttp: Boolean get() = scheme == "http" || scheme == "https"

    fun withScheme(newScheme: String): ParsedUrl =
        copy(scheme = newScheme, port = port?.takeUnless { it == 80 || it == 443 })

    override fun toString(): String = buildString {
        append(scheme).append("://")
        if (userInfo != null) append(userInfo).append('@')
        append(if (host.contains(':') && !host.startsWith("[")) "[$host]" else host)
        if (port != null) append(':').append(port)
        append(rest)
    }

    companion object {
        private val pattern = Regex("^([A-Za-z][A-Za-z0-9+.-]*):(?://([^/?#]*))?(.*)$", RegexOption.DOT_MATCHES_ALL)

        /** Returns null for unusable input. Non-hierarchical URLs (mailto:, about:) get an empty host. */
        fun parse(raw: String): ParsedUrl? {
            val m = pattern.matchEntire(raw.trim()) ?: return null
            val scheme = m.groupValues[1].lowercase()
            val authority = m.groups[2]?.value
            val tail = m.groupValues[3]
            if (authority == null) return ParsedUrl(scheme, "", null, null, tail)

            val at = authority.lastIndexOf('@')
            val userInfo = if (at >= 0) authority.substring(0, at) else null
            val hostPort = authority.substring(at + 1)

            val host: String
            var port: Int? = null
            if (hostPort.startsWith("[")) {
                val end = hostPort.indexOf(']')
                if (end < 0) return null
                host = hostPort.substring(1, end).lowercase()
                val after = hostPort.substring(end + 1)
                if (after.isNotEmpty()) {
                    if (!after.startsWith(":")) return null
                    port = parsePort(after.substring(1)) ?: return null
                }
            } else {
                val colon = hostPort.lastIndexOf(':')
                if (colon >= 0) {
                    host = hostPort.substring(0, colon).lowercase()
                    val portText = hostPort.substring(colon + 1)
                    if (portText.isNotEmpty()) port = parsePort(portText) ?: return null
                } else {
                    host = hostPort.lowercase()
                }
            }
            return ParsedUrl(scheme, host, port, userInfo, tail)
        }

        private fun parsePort(text: String): Int? =
            text.takeIf { it.all(Char::isDigit) && it.length <= 5 }?.toIntOrNull()?.takeIf { it in 0..65535 }
    }
}

object UrlUtils {
    const val DEFAULT_SEARCH_TEMPLATE = "https://www.google.com.ua/search?q={query}"
    private const val PLACEHOLDER = "{query}"

    enum class SecurityLevel { Internal, Secure, Local, NotSecure }

    private val shortcuts = mapOf(
        "g" to "https://www.google.com.ua/search?q={query}",
        "ddg" to "https://duckduckgo.com/?q={query}",
        "bing" to "https://www.bing.com/search?q={query}",
        "brave" to "https://search.brave.com/search?q={query}",
        "yt" to "https://www.youtube.com/results?search_query={query}",
        "wiki" to "https://uk.wikipedia.org/w/index.php?search={query}",
        "maps" to "https://www.google.com/maps/search/{query}",
    )

    private val explicitScheme = Regex("^[A-Za-z][A-Za-z0-9+.-]*://")
    private val shortcutPattern = Regex("^([A-Za-z]{1,6}):\\s*(\\S.*)$", RegexOption.DOT_MATCHES_ALL)
    private val ipv4 = Regex("^(25[0-5]|2[0-4]\\d|1?\\d?\\d)(\\.(25[0-5]|2[0-4]\\d|1?\\d?\\d)){3}$")
    private val ipv6Chars = Regex("^[0-9a-f:.]+$")
    private val whitespace = Regex("\\s")

    /** Lower-case ACE (Punycode) host without "*." prefix / trailing dot; "" for unusable input. */
    fun normalizeHost(value: String): String {
        var host = value.trim().lowercase()
        if (host.startsWith("*.")) host = host.substring(2)
        if (host.endsWith(".")) host = host.dropLast(1)
        if (host.isEmpty()) return ""
        if (host.startsWith("[") || host.contains(':')) return host.trim('[', ']')
        return try {
            IDN.toASCII(host, IDN.ALLOW_UNASSIGNED).lowercase()
        } catch (_: IllegalArgumentException) {
            ""
        }
    }

    /** True when [host] or any parent domain is in [set] (set holds ACE names). */
    fun hostInSet(host: String, set: Set<String>): Boolean {
        if (set.isEmpty()) return false
        var candidate = host
        while (candidate.isNotEmpty()) {
            if (candidate in set) return true
            val dot = candidate.indexOf('.')
            if (dot < 0) break
            candidate = candidate.substring(dot + 1)
        }
        return false
    }

    fun isIpAddress(host: String): Boolean {
        val h = host.trim('[', ']').lowercase()
        return ipv4.matches(h) || (h.contains(':') && ipv6Chars.matches(h))
    }

    /** Hosts that must never be force-upgraded to HTTPS (local/intranet names). */
    fun isLocalOrPrivateHost(host: String): Boolean {
        if (host.isEmpty() || !host.contains('.')) return true
        if (host == "localhost" || isIpAddress(host)) return true
        return host.endsWith(".local") || host.endsWith(".localhost") || host.endsWith(".internal") ||
            host.endsWith(".lan") || host.endsWith(".onion")
    }

    fun securityLevel(url: String): SecurityLevel {
        if (isInternalUrl(url)) return SecurityLevel.Internal
        val parsed = ParsedUrl.parse(url) ?: return SecurityLevel.NotSecure
        if (parsed.scheme == "https") return SecurityLevel.Secure
        return if (isLocalOrPrivateHost(normalizeHost(parsed.host))) SecurityLevel.Local else SecurityLevel.NotSecure
    }

    fun isValidSearchTemplate(candidate: String): Boolean {
        if (candidate.split(PLACEHOLDER).size != 2 || whitespace.containsMatchIn(candidate)) return false
        val parsed = ParsedUrl.parse(candidate.replace(PLACEHOLDER, "x")) ?: return false
        return parsed.scheme == "https" && parsed.host.isNotEmpty() && parsed.userInfo == null
    }

    fun percentEncode(text: String): String {
        val sb = StringBuilder()
        for (b in text.toByteArray(Charsets.UTF_8)) {
            val c = b.toInt() and 0xFF
            if (c.toChar() in 'A'..'Z' || c.toChar() in 'a'..'z' || c.toChar() in '0'..'9' ||
                c.toChar() == '-' || c.toChar() == '.' || c.toChar() == '_' || c.toChar() == '~'
            ) sb.append(c.toChar()) else sb.append('%').append("%02X".format(c))
        }
        return sb.toString()
    }

    fun searchUrl(query: String, template: String): String {
        val effective = if (isValidSearchTemplate(template)) template else DEFAULT_SEARCH_TEMPLATE
        return effective.replace(PLACEHOLDER, percentEncode(query.trim()))
    }

    /** Template for an address-bar keyword ("g", "ddg", "yt", ...) or null when unknown. */
    fun shortcutTemplate(keyword: String): String? = shortcuts[keyword.lowercase()]

    private fun looksLikeHost(host: String): Boolean =
        host.contains('.') || host == "localhost" || isIpAddress(host)

    private fun isHostSyntaxValid(host: String): Boolean {
        if (isIpAddress(host)) return true
        val ace = normalizeHost(host)
        return ace == "localhost" || HostFilter.isValidHostname(ace)
    }

    /** Converts address-bar text into a navigable http(s) URL or a search URL. */
    fun fromUserInput(input: String, searchTemplate: String): String {
        val value = input.trim()
        if (value.isEmpty()) return ""

        shortcutPattern.matchEntire(value)?.let { m ->
            val query = m.groupValues[2]
            if (!query.startsWith("//")) {
                shortcutTemplate(m.groupValues[1])?.let { return searchUrl(query, it) }
            }
        }

        fun asSearch() = searchUrl(value, searchTemplate)
        if (whitespace.containsMatchIn(value)) return asSearch()

        if (explicitScheme.containsMatchIn(value)) {
            val url = ParsedUrl.parse(value)
            return if (url != null && url.isHttp && url.host.isNotEmpty() && isHostSyntaxValid(url.host)) value else asSearch()
        }

        val guessed = ParsedUrl.parse("http://$value") ?: return asSearch()
        if (guessed.host.isEmpty() || !looksLikeHost(guessed.host) || !isHostSyntaxValid(guessed.host)) return asSearch()
        val scheme = if (isLocalOrPrivateHost(normalizeHost(guessed.host))) "http" else "https"
        return "$scheme://$value"
    }

    private val mainFrameSchemes = setOf("http", "https", "about", "blob", "data")

    /** Schemes WebView may navigate to in the main frame ("data" only for built-in pages). */
    fun isMainFrameSchemeAllowed(url: String): Boolean {
        val scheme = ParsedUrl.parse(url)?.scheme ?: return false
        return scheme in mainFrameSchemes
    }

    /** Links handed to other apps (never intent:, market:, file:, content:, javascript:). */
    fun isExternalScheme(url: String): Boolean =
        ParsedUrl.parse(url)?.scheme in setOf("mailto", "tel", "sms")

    fun isInternalUrl(url: String): Boolean {
        if (url.isBlank()) return true
        val scheme = ParsedUrl.parse(url)?.scheme
        return scheme == "data" || scheme == "about"
    }

    /** "host:port" (IPv4, hostname or [IPv6]) -> host/port; null when malformed. */
    fun parseHostPort(text: String): Pair<String, Int>? {
        val p = ParsedUrl.parse("socks5://" + text.trim()) ?: return null
        val port = p.port ?: return null
        if (p.host.isEmpty() || p.userInfo != null || p.rest.isNotEmpty() || port !in 1..65535) return null
        val host = normalizeHost(p.host)
        return if (host.isNotEmpty() && (isIpAddress(host) || host == "localhost" || HostFilter.isValidHostname(host))) host to port else null
    }

    /** Text for the address bar; IDN hosts are shown as Punycode (anti-homograph). */
    fun displayText(url: String): String {
        if (isInternalUrl(url)) return ""
        val parsed = ParsedUrl.parse(url) ?: return url
        if (parsed.host.all { it.code < 128 }) return url
        val ace = normalizeHost(parsed.host)
        return if (ace.isEmpty()) url else parsed.copy(host = ace).toString()
    }
}
