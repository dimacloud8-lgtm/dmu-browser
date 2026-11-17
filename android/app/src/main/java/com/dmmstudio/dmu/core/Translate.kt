package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asString

/** Pure logic of in-page translation (Google Translate "gtx" endpoint, batches of text nodes). */
object Translate {
    const val MAX_PAGE_CHARS = 120_000
    const val MAX_BATCH_CHARS = 4_000
    const val MAX_BATCH_ITEMS = 60

    data class Language(val code: String, val name: String)

    val languages: List<Language> = listOf(
        Language("uk", "Українська"), Language("en", "English"), Language("pl", "Polski"),
        Language("de", "Deutsch"), Language("fr", "Français"), Language("es", "Español"),
        Language("it", "Italiano"), Language("pt", "Português"), Language("cs", "Čeština"),
        Language("sk", "Slovenčina"), Language("ro", "Română"), Language("hu", "Magyar"),
        Language("tr", "Türkçe"), Language("ru", "Русский"), Language("ja", "日本語"),
        Language("ko", "한국어"), Language("zh-CN", "中文 (简体)"), Language("ar", "العربية"),
    )

    fun isSupportedLanguage(code: String): Boolean = languages.any { it.code == code }

    fun languageName(code: String): String = languages.firstOrNull { it.code == code }?.name ?: code

    fun endpointUrl(targetLanguage: String): String =
        "https://translate.googleapis.com/translate_a/single?client=gtx&sl=auto&tl=" +
            UrlUtils.percentEncode(targetLanguage) + "&dt=t&ie=UTF-8&oe=UTF-8"

    /** Splits texts into index batches limited by total characters and item count. */
    fun makeBatches(texts: List<String>, maxChars: Int = MAX_BATCH_CHARS, maxItems: Int = MAX_BATCH_ITEMS): List<List<Int>> {
        val batches = ArrayList<List<Int>>()
        var current = ArrayList<Int>()
        var chars = 0
        for (i in texts.indices) {
            val size = texts[i].length + 1 // + newline separator
            if (current.isNotEmpty() && (chars + size > maxChars || current.size >= maxItems)) {
                batches += current
                current = ArrayList()
                chars = 0
            }
            current += i
            chars += size
        }
        if (current.isNotEmpty()) batches += current
        return batches
    }

    fun requestBody(texts: List<String>): String =
        "q=" + UrlUtils.percentEncode(texts.joinToString("\n") { it.replace('\n', ' ') })

    data class Translation(val lines: List<String>, val detectedLanguage: String)

    /** Parses the endpoint answer; null when the line count does not match [expected]. */
    fun splitTranslation(response: String, expected: Int): Translation? {
        val root = Json.parseOrNull(response).asList() ?: return null
        val segments = root.getOrNull(0).asList() ?: return null
        if (segments.isEmpty()) return null

        val joined = StringBuilder()
        for (segment in segments) joined.append(segment.asList()?.getOrNull(0).asString())

        val lines = joined.toString().split('\n').toMutableList()
        while (lines.size > expected && lines.last().isBlank()) lines.removeAt(lines.lastIndex)
        if (lines.size != expected) return null
        return Translation(lines.map { it.trim() }, root.getOrNull(2).asString())
    }

    fun primaryLanguage(tag: String): String = tag.trim().lowercase().split('-', '_').first()

    fun needsTranslation(pageLanguage: String, userLanguage: String): Boolean {
        val page = primaryLanguage(pageLanguage)
        if (page.isEmpty() || page == "x" || page == "und") return false
        return page != primaryLanguage(userLanguage)
    }

    /** Replaces `__TOKEN__` placeholders of an asset script with JSON-encoded values. */
    fun fillScript(template: String, values: Map<String, Any?>): String {
        var script = template
        for ((token, value) in values) script = script.replace("__${token}__", Json.stringify(value))
        return script
    }
}
