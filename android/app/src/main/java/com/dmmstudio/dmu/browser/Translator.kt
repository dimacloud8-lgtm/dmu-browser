package com.dmmstudio.dmu.browser

import com.dmmstudio.dmu.core.Translate
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.net.HttpURLConnection
import java.net.InetSocketAddress
import java.net.Proxy
import java.net.URL

/** Network part of in-page translation. Tor tabs pass a SOCKS [proxy] so text never leaves directly. */
object Translator {
    private const val MAX_RESPONSE_BYTES = 2 * 1024 * 1024
    private const val SINGLE_FALLBACK_LIMIT = 80

    fun socksProxy(host: String, port: Int): Proxy = Proxy(Proxy.Type.SOCKS, InetSocketAddress(host, port))

    /** Translates every text; null when the service is unreachable or answers unexpectedly. */
    suspend fun translateAll(texts: List<String>, target: String, proxy: Proxy?): List<String>? = withContext(Dispatchers.IO) {
        val result = arrayOfNulls<String>(texts.size)
        var fallbackBudget = SINGLE_FALLBACK_LIMIT
        for (batch in Translate.makeBatches(texts)) {
            val chunk = batch.map { texts[it] }
            val answer = post(target, chunk, proxy)
            val lines = answer?.lines
            if (lines != null) {
                batch.forEachIndexed { i, index -> result[index] = lines[i] }
                continue
            }
            // Line count mismatch: retry the items one by one (bounded), keeping the original on failure.
            for (index in batch) {
                if (fallbackBudget-- <= 0) break
                result[index] = post(target, listOf(texts[index]), proxy)?.lines?.singleOrNull()
            }
        }
        if (result.all { it == null }) null else result.mapIndexed { i, t -> t ?: texts[i] }
    }

    // InputStream.readNBytes is API 33+; minSdk is 26.
    private fun readLimited(input: java.io.InputStream): ByteArray? = input.use { stream ->
        val out = java.io.ByteArrayOutputStream()
        val buffer = ByteArray(8192)
        while (true) {
            val n = stream.read(buffer)
            if (n < 0) break
            if (out.size() + n > MAX_RESPONSE_BYTES) return@use null
            out.write(buffer, 0, n)
        }
        out.toByteArray()
    }

    private fun post(target: String, chunk: List<String>, proxy: Proxy?): Translate.Translation? = try {
        val url = URL(Translate.endpointUrl(target))
        val connection = (if (proxy != null) url.openConnection(proxy) else url.openConnection()) as HttpURLConnection
        try {
            connection.requestMethod = "POST"
            connection.doOutput = true
            connection.connectTimeout = 10_000
            connection.readTimeout = 20_000
            connection.setRequestProperty("Content-Type", "application/x-www-form-urlencoded; charset=UTF-8")
            connection.setRequestProperty("User-Agent", "Mozilla/5.0")
            connection.outputStream.use { it.write(Translate.requestBody(chunk).toByteArray(Charsets.UTF_8)) }
            if (connection.responseCode != 200) null
            else {
                val bytes = readLimited(connection.inputStream)
                if (bytes == null) null else Translate.splitTranslation(String(bytes, Charsets.UTF_8), chunk.size)
            }
        } finally {
            connection.disconnect()
        }
    } catch (_: Exception) {
        null
    }
}
