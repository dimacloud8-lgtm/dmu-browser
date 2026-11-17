package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class TranslateReaderTest {
    @Test fun batches() {
        val texts = listOf("a".repeat(10), "b".repeat(10), "c".repeat(10), "d")
        assertEquals(listOf(listOf(0, 1), listOf(2, 3)), Translate.makeBatches(texts, maxChars = 25, maxItems = 10))
        assertEquals(listOf(listOf(0), listOf(1), listOf(2), listOf(3)), Translate.makeBatches(texts, maxChars = 100, maxItems = 1))
        assertTrue(Translate.makeBatches(emptyList()).isEmpty())
    }

    @Test fun splitsTranslation() {
        val response = """[[["Привіт\n","Hello\n",null,null,1],["світ","world",null,null,1]],null,"en"]"""
        val t = Translate.splitTranslation(response, 2)!!
        assertEquals(listOf("Привіт", "світ"), t.lines); assertEquals("en", t.detectedLanguage)
        assertNull(Translate.splitTranslation(response, 3))
        assertNull(Translate.splitTranslation("garbage", 1))
    }

    @Test fun languageLogic() {
        assertFalse(Translate.needsTranslation("uk-UA", "uk")); assertTrue(Translate.needsTranslation("en", "uk"))
        assertFalse(Translate.needsTranslation("", "uk")); assertFalse(Translate.needsTranslation("und", "uk"))
        assertTrue(Translate.isSupportedLanguage("zh-CN")); assertFalse(Translate.isSupportedLanguage("xx"))
    }

    @Test fun fillScriptEncodesAsJson() {
        val s = Translate.fillScript("f(__A__, __B__)", mapOf("A" to listOf("x\"y"), "B" to 5))
        assertEquals("f([\"x\\\"y\"], 5)", s)
    }

    private val template = "<title>{{TITLE}}</title><i>{{ACCENT}}</i>{{ORIGINAL}}|{{META}}|{{BODY}}|{{DARK_INDEX}}"

    private fun article(json: String) = (Reader.parseArticle(json) as Reader.ParseResult.Ok).article

    private val sample = """{"title":"T <b>","byline":"By","site":"Site","lang":"en","chars":400,"blocks":[
      {"t":"h","l":9,"x":"Head"},
      {"t":"p","r":[{"x":"Hello "},{"x":"link","h":"https://a.example/x?y=1&z=2"},{"x":"bad","h":"javascript:alert(1)"}]},
      {"t":"img","s":"javascript:alert(1)","a":"x"},
      {"t":"img","s":"https://i.example/a.png","a":"\"onerror=x","c":"cap"},
      {"t":"ul","i":[[{"x":"one"}],[{"x":"<script>"}]]},
      {"t":"script","x":"alert(1)"}]}"""

    @Test fun rendersWhitelistOnly() {
        val html = Reader.renderHtml(template, article(sample), "https://orig.example/p", dark = true, accent = "red;}")
        assertTrue("<h4>Head</h4>" in html)
        assertTrue("href=\"https://a.example/x?y=1&amp;z=2\"" in html)
        assertFalse("javascript:" in html.replace("bad", ""))
        assertTrue("alt=\"&quot;onerror=x\"" in html)
        assertTrue("<li>&lt;script&gt;</li>" in html)
        assertTrue("<title>T &lt;b&gt;</title>" in html)
        assertTrue("#2f6df6" in html && "|2" in html)
        assertFalse("<script>alert" in html)
        assertEquals(1, Regex("<img ").findAll(html).count())
    }

    @Test fun placeholderInjectionIsInert() {
        val a = article("""{"title":"{{BODY}}","chars":400,"blocks":[{"t":"p","r":[{"x":"{{TITLE}}"}]},{"t":"h","x":"x"}]}""")
        val html = Reader.renderHtml("{{TITLE}}|{{BODY}}", a, "", false, "#000000")
        assertEquals("{{BODY}}|<p>{{TITLE}}</p><h2>x</h2>", html)
    }

    @Test fun rejectsShortOrBroken() {
        assertTrue(Reader.parseArticle("""{"chars":10,"blocks":[{},{}]}""") is Reader.ParseResult.NotArticle)
        assertTrue(Reader.parseArticle("nope") is Reader.ParseResult.NotArticle)
    }

    @Test fun internalPagesEscapeInput() {
        val html = Pages.error("<b>x</b>", "https://a.example/?q=\"><script>alert(1)</script>")
        assertFalse("<script>" in html)
        assertTrue("&lt;b&gt;x&lt;/b&gt;" in html)
        assertTrue("href=\"dmu-action:reload\"" in html)
        assertTrue(Pages.httpsOnlyFailed("a.example", "tok").contains("dmu-action:allow-http/tok"))
    }
}
