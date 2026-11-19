package com.dmmstudio.dmu.data

import android.content.Context
import android.media.AudioAttributes
import android.os.Handler
import android.os.Looper
import android.speech.tts.TextToSpeech
import android.speech.tts.UtteranceProgressListener
import android.speech.tts.Voice
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import com.dmmstudio.dmu.core.SpeechItem
import com.dmmstudio.dmu.core.SpeechPlan
import com.dmmstudio.dmu.core.SpeechRate
import java.util.Locale

/**
 * Озвучення сторінки через системний [TextToSpeech]. Читає по одному фрагменту; пауза = зупинка з пам'яттю позиції.
 * Усі виклики та колбеки — на головному потоці. Стан доступний для Compose.
 */
class SpeechEngine(
    private val context: Context,
    private val rate: () -> Int,
    private val pitch: () -> Int,
    private val voiceName: () -> String,
    private val onActiveChanged: (active: Boolean) -> Unit,
) {
    enum class Mode { Idle, Loading, Playing, Paused }

    var mode by mutableStateOf(Mode.Idle)
        private set
    var index by mutableStateOf(0)
        private set
    var count by mutableStateOf(0)
        private set
    var title by mutableStateOf("")
        private set
    var error by mutableStateOf("")
        private set

    /** Викликається, коли починається читання нового абзацу сторінки. */
    var onParagraph: ((Int) -> Unit)? = null
    /** Викликається, коли читання завершилося або зупинене. */
    var onEnded: (() -> Unit)? = null

    private val main = Handler(Looper.getMainLooper())
    private var tts: TextToSpeech? = null
    private var ready = false
    private var items: List<SpeechItem> = emptyList()
    private var lang = ""
    private var generation = 0
    private var lastPara = -1
    private var wasActive = false

    val isActive: Boolean get() = mode != Mode.Idle
    val currentParagraph: Int get() = items.getOrNull(index)?.para ?: -1

    fun start(pageTitle: String, pageLang: String, paragraphs: List<String>, fromPara: Int = 0) {
        stopInternal(notify = false)
        items = SpeechPlan.build(paragraphs)
        if (items.isEmpty()) { error = "На сторінці немає тексту для озвучення"; changeMode(Mode.Idle); return }
        title = pageTitle
        lang = pageLang
        count = items.size
        index = SpeechPlan.indexOfParagraph(items, fromPara)
        lastPara = -1
        error = ""
        generation++
        changeMode(Mode.Loading)
        ensureEngine { speakCurrent() }
    }

    fun pause() {
        if (mode != Mode.Playing) return
        generation++
        tts?.stop()
        changeMode(Mode.Paused)
    }

    fun resume() {
        if (mode != Mode.Paused) return
        generation++
        changeMode(Mode.Playing)
        speakCurrent()
    }

    fun toggle() = if (mode == Mode.Playing) pause() else resume()

    fun next() {
        val target = SpeechPlan.nextParagraph(items, index)
        if (target == null) stop() else jump(target)
    }

    fun previous() { if (items.isNotEmpty()) jump(SpeechPlan.previousParagraph(items, index)) }

    fun stop() = stopInternal(notify = true)

    /** Нова швидкість/висота/голос діють одразу: поточний фрагмент починається спочатку. */
    fun applySettings() {
        if (mode == Mode.Playing) { generation++; speakCurrent() }
    }

    /** Голоси, доречні для мови сторінки (або всі, якщо мова невідома); без мережевих — вони надсилають текст на сервери. */
    fun voices(): List<Voice> {
        val all = tts?.voices?.filter { !it.isNetworkConnectionRequired }.orEmpty()
        val code = lang.substringBefore('-').lowercase()
        val matching = if (code.isEmpty()) all else all.filter { it.locale.language.equals(code, true) }
        return (matching.ifEmpty { all }).sortedBy { it.name }
    }

    fun shutdown() {
        stopInternal(notify = false)
        tts?.shutdown()
        tts = null
        ready = false
    }

    // ---------- внутрішнє ----------

    private fun jump(target: Int) {
        index = target.coerceIn(0, (items.size - 1).coerceAtLeast(0))
        lastPara = -1
        generation++
        if (mode == Mode.Playing) speakCurrent() else onParagraph?.invoke(currentParagraph)
    }

    private fun changeMode(newMode: Mode) {
        mode = newMode
        val active = newMode != Mode.Idle
        if (active != wasActive) { wasActive = active; onActiveChanged(active) }
    }

    private fun stopInternal(notify: Boolean) {
        generation++
        tts?.stop()
        val had = mode != Mode.Idle
        pending = null
        changeMode(Mode.Idle)
        if (notify && had) onEnded?.invoke()
    }

    private fun ensureEngine(whenReady: () -> Unit) {
        if (ready) return whenReady()
        pending = whenReady        // остання дія виграє, якщо start() викликано повторно під час ініціалізації
        if (tts != null) return    // ініціалізація вже триває: pending виконається з її колбека
        tts = TextToSpeech(context) { status ->
            main.post {
                if (status == TextToSpeech.SUCCESS && mode != Mode.Loading) {
                    pending = null      // зупинено, поки синтезатор ініціалізувався
                    ready = true
                    tts?.setOnUtteranceProgressListener(listener)
                    return@post
                }
                if (status != TextToSpeech.SUCCESS) {
                    error = "Синтезатор мовлення недоступний"
                    tts?.shutdown(); tts = null
                    stopInternal(notify = true)
                    return@post
                }
                ready = true
                tts?.setAudioAttributes(
                    AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build()
                )
                tts?.setOnUtteranceProgressListener(listener)
                pending?.invoke()
                pending = null
            }
        }
    }

    private var pending: (() -> Unit)? = null

    private fun configureVoice(): Boolean {
        val engine = tts ?: return false
        val wanted = voiceName()
        val voice = voices().firstOrNull { it.name == wanted }
        if (voice != null) { engine.voice = voice; return true }
        val locale = if (lang.isBlank()) Locale.getDefault() else Locale.forLanguageTag(lang)
        val availability = engine.isLanguageAvailable(locale)
        if (availability >= TextToSpeech.LANG_AVAILABLE) { engine.language = locale; return true }
        if (lang.isNotBlank() && engine.isLanguageAvailable(Locale.getDefault()) >= TextToSpeech.LANG_AVAILABLE) engine.language = Locale.getDefault()
        return true
    }

    private fun speakCurrent() {
        val engine = tts ?: return
        val item = items.getOrNull(index)
        if (item == null) return stopInternal(notify = true)
        configureVoice()
        engine.setSpeechRate(SpeechRate.toFactor(rate()))
        engine.setPitch(pitch().coerceIn(50, 200) / 100f)
        changeMode(Mode.Playing)
        if (item.para != lastPara) {
            lastPara = item.para
            onParagraph?.invoke(item.para)
            if (mode != Mode.Playing) return   // колбек міг зупинити читання
        }
        val result = engine.speak(item.text, TextToSpeech.QUEUE_FLUSH, null, "$generation:$index")
        if (result != TextToSpeech.SUCCESS) {
            error = "Не вдалося озвучити текст"
            stopInternal(notify = true)
        }
    }

    private val listener = object : UtteranceProgressListener() {
        override fun onStart(utteranceId: String?) {}

        override fun onDone(utteranceId: String?) {
            main.post {
                // Відповіді застарілих фрагментів (після паузи/переходу) ігноруються.
                if (utteranceId != "$generation:$index" || mode != Mode.Playing) return@post
                index++
                if (index >= items.size) stopInternal(notify = true) else speakCurrent()
            }
        }

        @Deprecated("Deprecated in Java")
        override fun onError(utteranceId: String?) {
            main.post {
                if (utteranceId != "$generation:$index") return@post
                error = "Помилка синтезатора мовлення"
                stopInternal(notify = true)
            }
        }
    }
}
