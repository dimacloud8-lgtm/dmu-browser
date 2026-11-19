package com.dmmstudio.dmu.core

/** Фрагмент для синтезатора: [para] — індекс абзацу на сторінці (для підсвічування). */
data class SpeechItem(val para: Int, val text: String)

/** Розбиття тексту сторінки на фрагменти, придатні для синтезатора, та навігація за абзацами. */
object SpeechPlan {
    /** TextToSpeech.getMaxSpeechInputLength() ≥ 4000; лишаємо запас. */
    const val MAX_UTTERANCE = 3500
    const val MAX_PARAGRAPHS = 800
    const val MAX_CHARS = 250_000

    fun build(paragraphs: List<String>, maxLen: Int = MAX_UTTERANCE): List<SpeechItem> {
        val out = ArrayList<SpeechItem>()
        var budget = MAX_CHARS
        for ((index, raw) in paragraphs.take(MAX_PARAGRAPHS).withIndex()) {
            val text = raw.replace(Regex("\\s+"), " ").trim()
            if (text.isEmpty() || budget <= 0 || text.none { it.isLetterOrDigit() }) continue
            budget -= text.length
            splitLong(text, maxLen).forEach { out += SpeechItem(index, it) }
        }
        return out
    }

    /** Ділить за межами речень; якщо речення задовге — за пробілами; у крайньому разі — жорстко. */
    fun splitLong(text: String, maxLen: Int): List<String> {
        if (text.length <= maxLen) return listOf(text)
        val parts = ArrayList<String>()
        var rest = text
        while (rest.length > maxLen) {
            val window = rest.substring(0, maxLen)
            var cut = Regex("[.!?…]\\s").findAll(window).lastOrNull()?.range?.last ?: -1
            if (cut < maxLen / 3) cut = window.lastIndexOf(' ')
            if (cut < maxLen / 3) cut = maxLen - 1
            parts += rest.substring(0, cut + 1).trim()
            rest = rest.substring(cut + 1).trim()
        }
        if (rest.isNotEmpty()) parts += rest
        return parts.filter { it.isNotEmpty() }
    }

    /** Індекс першого фрагмента наступного абзацу або null, якщо абзаци скінчилися. */
    fun nextParagraph(items: List<SpeechItem>, index: Int): Int? {
        val para = items.getOrNull(index)?.para ?: return null
        return items.indexOfFirst { it.para > para }.takeIf { it >= 0 }
    }

    /** Початок поточного абзацу, якщо ми всередині нього; інакше початок попереднього. */
    fun previousParagraph(items: List<SpeechItem>, index: Int): Int {
        val para = items.getOrNull(index)?.para ?: return 0
        val start = items.indexOfFirst { it.para == para }
        if (index > start) return start
        val prev = items.getOrNull(start - 1)?.para ?: return 0
        return items.indexOfFirst { it.para == prev }
    }

    /** Індекс першого фрагмента абзацу з номером >= [para]. */
    fun indexOfParagraph(items: List<SpeechItem>, para: Int): Int =
        items.indexOfFirst { it.para >= para }.let { if (it < 0) 0 else it }
}

object SpeechRate {
    const val MIN = 50
    const val MAX = 300
    val steps = listOf(50, 75, 100, 125, 150, 175, 200, 250, 300)

    fun toFactor(percent: Int): Float = percent.coerceIn(MIN, MAX) / 100f

    /** Наступне значення зі списку [steps] у напрямку [delta] (±1). */
    fun step(current: Int, delta: Int): Int {
        val i = steps.indexOfFirst { it >= current }.let { if (it < 0) steps.lastIndex else it }
        val base = if (steps[i] == current) i else if (delta > 0) i - 1 else i
        return steps[(base + delta).coerceIn(0, steps.lastIndex)]
    }
}
