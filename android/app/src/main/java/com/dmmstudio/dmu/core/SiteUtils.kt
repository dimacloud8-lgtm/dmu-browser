package com.dmmstudio.dmu.core

/** Registrable-domain heuristics without a public-suffix list (covers the common "co.uk"/"com.ua" shapes). */
object SiteUtils {
    private val secondLevelLabels = setOf("co", "com", "org", "net", "gov", "edu", "ac", "or", "ne", "go", "mil")

    /** "a.b.example.co.uk" -> "example.co.uk"; IP addresses and single labels are returned as is. */
    fun siteOf(rawHost: String): String {
        val host = UrlUtils.normalizeHost(rawHost)
        if (host.isEmpty() || UrlUtils.isIpAddress(host) || !host.contains('.')) return host
        val labels = host.split('.')
        if (labels.size <= 2) return host
        val country = labels.last().length == 2 && labels[labels.size - 2] in secondLevelLabels
        return labels.takeLast(if (country) 3 else 2).joinToString(".")
    }

    fun isThirdParty(pageHost: String, requestHost: String): Boolean {
        val page = siteOf(pageHost)
        val request = siteOf(requestHost)
        return page.isNotEmpty() && request.isNotEmpty() && page != request
    }
}
