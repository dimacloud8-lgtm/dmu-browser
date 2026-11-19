package com.dmmstudio.dmu.data

import android.os.Handler
import android.os.Looper
import com.dmmstudio.dmu.core.AiErrors
import com.dmmstudio.dmu.core.AiPrompts
import com.dmmstudio.dmu.core.SseParser
import java.io.BufferedReader
import java.io.IOException
import java.io.InputStreamReader
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.Executors

/**
 * Потоковий клієнт API повідомлень Anthropic. Хост фіксований, перенаправлення вимкнені, тож ключ не може потрапити
 * на інший сервер. Усі колбеки викликаються на головному потоці.
 */
class AiClient {
    class Result(val ok: Boolean, val message: String = "", val truncated: Boolean = false)

    private val pool = Executors.newSingleThreadExecutor()
    private val main = Handler(Looper.getMainLooper())
    @Volatile private var connection: HttpURLConnection? = null
    @Volatile private var generation = 0

    /** Запускає запит; новий виклик скасовує попередній. */
    fun stream(apiKey: String, body: String, onText: (String) -> Unit, onFinish: (Result) -> Unit) {
        cancel()
        val id = ++generation
        pool.execute {
            fun alive() = id == generation
            fun deliver(block: () -> Unit) { main.post { if (alive()) block() } }
            var conn: HttpURLConnection? = null
            try {
                conn = (URL(ENDPOINT).openConnection() as HttpURLConnection).apply {
                    requestMethod = "POST"
                    instanceFollowRedirects = false
                    connectTimeout = 15_000
                    readTimeout = 90_000
                    doOutput = true
                    setRequestProperty("x-api-key", apiKey)
                    setRequestProperty("anthropic-version", AiPrompts.API_VERSION)
                    setRequestProperty("content-type", "application/json")
                    setRequestProperty("accept", "text/event-stream")
                }
                connection = conn
                conn.outputStream.use { it.write(body.toByteArray(Charsets.UTF_8)) }
                val code = conn.responseCode
                if (code != 200) {
                    val error = (conn.errorStream ?: conn.inputStream)?.use { stream ->
                        val buffer = ByteArray(MAX_ERROR_BYTES)
                        var size = 0
                        while (size < buffer.size) {
                            val n = stream.read(buffer, size, buffer.size - size)
                            if (n < 0) break
                            size += n
                        }
                        String(buffer, 0, size, Charsets.UTF_8)
                    }.orEmpty()
                    deliver { onFinish(Result(false, AiErrors.fromBody(error, code))) }
                    return@execute
                }
                val parser = SseParser()
                var truncated = false
                BufferedReader(InputStreamReader(conn.inputStream, Charsets.UTF_8)).use { reader ->
                    while (alive()) {
                        val line = reader.readLine() ?: break
                        when (val event = parser.feed(line)) {
                            is SseParser.Event.Text -> deliver { onText(event.text) }
                            is SseParser.Event.Stop -> if (event.reason == "max_tokens") truncated = true
                            is SseParser.Event.Failure -> { deliver { onFinish(Result(false, event.message)) }; return@execute }
                            null -> Unit
                        }
                    }
                }
                val cut = truncated
                deliver { onFinish(Result(true, truncated = cut)) }
            } catch (e: IOException) {
                if (alive()) deliver { onFinish(Result(false, "Немає з'єднання з сервером або його перервано")) }
            } catch (e: Exception) {
                if (alive()) deliver { onFinish(Result(false, "Не вдалося виконати запит")) }
            } finally {
                runCatching { conn?.disconnect() }
                if (connection === conn) connection = null
            }
        }
    }

    /** Скасовує поточний запит: відповіді, що ще надійдуть, ігноруються. */
    fun cancel() {
        generation++
        val conn = connection
        if (conn != null) pool.execute { runCatching { conn.disconnect() } }   // не на UI-потоці
    }

    private companion object {
        const val ENDPOINT = "https://api.anthropic.com/v1/messages"
        const val MAX_ERROR_BYTES = 8 * 1024
    }
}
