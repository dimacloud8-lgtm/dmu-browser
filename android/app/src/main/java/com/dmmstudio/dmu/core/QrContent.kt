package com.dmmstudio.dmu.core

/** What a scanned QR payload is, and whether it may be opened. Dangerous schemes are never opened. */
sealed interface QrContent {
    val text: String

    /** Plain http(s) link; [host] is shown to the user before opening. */
    class Link(override val text: String, val host: String, val insecure: Boolean) : QrContent

    class Text(override val text: String) : QrContent

    /** javascript:, data:, file:, intent: and similar: only copying is offered. */
    class Unsafe(override val text: String, val scheme: String) : QrContent

    companion object {
        const val MAX_LENGTH = 4096
        private val dangerous = setOf("javascript", "data", "file", "intent", "content", "vbscript", "blob", "android-app")

        fun classify(raw: String): QrContent {
            val text = raw.trim().take(MAX_LENGTH)
            val scheme = Regex("^([a-zA-Z][a-zA-Z0-9+.-]*):").find(text)?.groupValues?.get(1)?.lowercase()
            if (scheme != null && scheme in dangerous) return Unsafe(text, scheme)
            val parsed = ParsedUrl.parse(text)
            if (parsed != null && parsed.isHttp && parsed.host.isNotEmpty() && text.none { it.isWhitespace() }) {
                return Link(text, UrlUtils.normalizeHost(parsed.host), parsed.scheme == "http")
            }
            return Text(text)
        }
    }
}
