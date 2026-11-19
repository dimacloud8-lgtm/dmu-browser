package com.dmmstudio.dmu.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class SpeechTest {
    @Test
    fun buildSkipsEmptyAndSymbolOnlyParagraphsButKeepsIndexes() {
        val items = SpeechPlan.build(listOf("Привіт  світе", "  ", "—•—", "Друге\nречення."))
        assertEquals(listOf(0, 3), items.map { it.para })
        assertEquals("Привіт світе", items[0].text)
        assertEquals("Друге речення.", items[1].text)
    }

    @Test
    fun longParagraphIsSplitAtSentencesWithinLimit() {
        val sentence = "Це доволі коротке речення. "
        val text = sentence.repeat(40).trim()
        val parts = SpeechPlan.splitLong(text, 200)
        assertTrue(parts.size > 1)
        assertTrue(parts.all { it.length <= 200 })
        assertTrue(parts.dropLast(1).all { it.endsWith(".") })
        assertEquals(text.replace(" ", ""), parts.joinToString("").replace(" ", ""))
    }

    @Test
    fun splitFallsBackToSpacesAndHardCuts() {
        val words = (1..100).joinToString(" ") { "слово$it" }
        assertTrue(SpeechPlan.splitLong(words, 120).all { it.length <= 120 })
        val blob = "x".repeat(1000)
        val parts = SpeechPlan.splitLong(blob, 300)
        assertTrue(parts.all { it.length <= 300 })
        assertEquals(1000, parts.sumOf { it.length })
    }

    @Test
    fun paragraphNavigation() {
        val items = listOf(SpeechItem(0, "a"), SpeechItem(0, "b"), SpeechItem(2, "c"), SpeechItem(5, "d"))
        assertEquals(2, SpeechPlan.nextParagraph(items, 0))
        assertEquals(3, SpeechPlan.nextParagraph(items, 2))
        assertNull(SpeechPlan.nextParagraph(items, 3))
        assertEquals(0, SpeechPlan.previousParagraph(items, 1))   // всередині абзацу -> його початок
        assertEquals(0, SpeechPlan.previousParagraph(items, 2))   // на початку -> початок попереднього
        assertEquals(2, SpeechPlan.previousParagraph(items, 3))
        assertEquals(2, SpeechPlan.indexOfParagraph(items, 1))
        assertEquals(0, SpeechPlan.indexOfParagraph(items, 99))
    }

    @Test
    fun hugeInputIsBounded() {
        val items = SpeechPlan.build(List(5000) { "Абзац номер $it." })
        assertTrue(items.last().para < SpeechPlan.MAX_PARAGRAPHS)
    }

    @Test
    fun rateSteps() {
        assertEquals(125, SpeechRate.step(100, 1))
        assertEquals(75, SpeechRate.step(100, -1))
        assertEquals(125, SpeechRate.step(110, 1))
        assertEquals(100, SpeechRate.step(110, -1))
        assertEquals(300, SpeechRate.step(300, 1))
        assertEquals(50, SpeechRate.step(50, -1))
        assertEquals(1.5f, SpeechRate.toFactor(150), 0.001f)
        assertEquals(3f, SpeechRate.toFactor(9999), 0.001f)
    }

    @Test
    fun settingsClampTts() {
        val s = Settings.fromJson("""{"ttsRate":9999,"ttsPitch":1,"ttsVoice":"uk-ua-x-ukf-local"}""")
        assertEquals(300, s.ttsRate)
        assertEquals(50, s.ttsPitch)
        assertEquals("uk-ua-x-ukf-local", s.ttsVoice)
        assertEquals(100, Settings.fromJson("{}").ttsRate)
    }
}
