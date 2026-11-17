package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asInt
import com.dmmstudio.dmu.core.Json.asList
import com.dmmstudio.dmu.core.Json.asObject
import com.dmmstudio.dmu.core.Json.asString

/**
 * Reader mode. The page's own HTML never reaches the reader view: [renderHtml] builds it from
 * a whitelist of blocks (headings, paragraphs, lists, quotes, code, images, http(s) links), all escaped.
 */
object Reader {
    const val MAX_BLOCKS = 800
    const val MAX_CHARS = 300_000
    const val MIN_CHARS = 250

    data class Article(
        val title: String,
        val byline: String,
        val siteName: String,
        val language: String,
        val blocks: List<Map<String, Any?>>,
        val characters: Int,
    )

    sealed interface ParseResult {
        data class Ok(val article: Article) : ParseResult
        data class NotArticle(val message: String) : ParseResult
    }

    fun parseArticle(json: String): ParseResult {
        val obj = Json.parseOrNull(json).asObject() ?: return ParseResult.NotArticle("Не вдалося прочитати сторінку")
        val blocks = obj["blocks"].asList().orEmpty().mapNotNull { it.asObject() }.take(MAX_BLOCKS)
        val article = Article(
            title = obj["title"].asString().trim().take(300),
            byline = obj["byline"].asString().trim().take(120),
            siteName = obj["site"].asString().trim().take(100),
            language = obj["lang"].asString().take(20),
            blocks = blocks,
            characters = obj["chars"].asInt(),
        )
        if (article.characters < MIN_CHARS || blocks.size < 2) {
            return ParseResult.NotArticle("Ця сторінка не схожа на статтю")
        }
        return ParseResult.Ok(article)
    }

    fun escape(text: String): String {
        val sb = StringBuilder(text.length + 16)
        for (c in text) {
            when (c) {
                '&' -> sb.append("&amp;")
                '<' -> sb.append("&lt;")
                '>' -> sb.append("&gt;")
                '"' -> sb.append("&quot;")
                '\'' -> sb.append("&#39;")
                else -> sb.append(c)
            }
        }
        return sb.toString()
    }

    private fun webUrl(value: String): String? {
        val url = ParsedUrl.parse(value) ?: return null
        return if (url.isHttp && url.host.isNotEmpty()) value else null
    }

    private fun renderRuns(runs: List<Any?>?): String {
        val html = StringBuilder()
        for (value in runs.orEmpty()) {
            val run = value.asObject() ?: continue
            val text = run["x"].asString()
            if (text.isEmpty()) continue
            val link = webUrl(run["h"].asString())
            if (link != null) {
                html.append("<a href=\"").append(escape(link)).append("\" rel=\"noreferrer noopener\">")
                    .append(escape(text)).append("</a>")
            } else html.append(escape(text))
        }
        return html.toString()
    }

    private fun renderBlock(block: Map<String, Any?>): String {
        val type = block["t"].asString()
        return when (type) {
            "h" -> {
                val level = block["l"].asInt(2).coerceIn(2, 4)
                "<h$level>${escape(block["x"].asString())}</h$level>"
            }
            "p" -> renderRuns(block["r"].asList()).let { if (it.isEmpty()) "" else "<p>$it</p>" }
            "q" -> "<blockquote>${renderRuns(block["r"].asList())}</blockquote>"
            "pre" -> "<pre>${escape(block["x"].asString())}</pre>"
            "ul", "ol" -> {
                val items = block["i"].asList().orEmpty()
                    .map { renderRuns(it.asList()) }.filter { it.isNotEmpty() }
                    .joinToString("") { "<li>$it</li>" }
                if (items.isEmpty()) "" else "<$type>$items</$type>"
            }
            "img" -> {
                val src = webUrl(block["s"].asString()) ?: return ""
                val caption = block["c"].asString()
                "<figure><img src=\"${escape(src)}\" alt=\"${escape(block["a"].asString())}\" loading=\"lazy\" " +
                    "referrerpolicy=\"no-referrer\">" +
                    (if (caption.isEmpty()) "" else "<figcaption>${escape(caption)}</figcaption>") + "</figure>"
            }
            else -> ""
        }
    }

    private val hexColor = Regex("^#[0-9a-fA-F]{6}$")

    /** [template] is assets/reader.html with {{TOKEN}} placeholders. */
    fun renderHtml(template: String, article: Article, originalUrl: String, dark: Boolean, accent: String): String {
        val accentColor = if (hexColor.matches(accent)) accent else "#2f6df6"
        val body = article.blocks.joinToString("") { renderBlock(it) }

        val original = webUrl(originalUrl)?.let { link ->
            val host = ParsedUrl.parse(link)?.host.orEmpty()
            "<a href=\"${escape(link)}\" rel=\"noreferrer noopener\">${escape(host)}</a>"
        }.orEmpty()
        val meta = listOf(article.byline, article.siteName).filter { it.isNotEmpty() }.joinToString(" · ") { escape(it) }

        val values = mapOf(
            "LANG" to escape(article.language.ifEmpty { "uk" }),
            "TITLE" to escape(article.title),
            "BG" to if (dark) "#16181c" else "#ffffff",
            "FG" to if (dark) "#e1e3e6" else "#1b1d21",
            "MUTED" to if (dark) "#8c9199" else "#6b7280",
            "ACCENT" to accentColor,
            "ORIGINAL" to if (original.isEmpty()) "" else "· $original",
            "META" to meta,
            "BODY" to body,
            "DARK_INDEX" to if (dark) "2" else "0",
        )
        // Single pass so substituted page text can never be re-interpreted as a placeholder.
        return Regex("\\{\\{([A-Z_]+)\\}\\}").replace(template) { m -> values[m.groupValues[1]] ?: "" }
    }
}
