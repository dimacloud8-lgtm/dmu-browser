package com.dmmstudio.dmu.core

/**
 * Strict, dependency-free JSON (RFC 8259).
 * Values: Map<String, Any?>, List<Any?>, String, Long, Double, Boolean, null.
 * Unlike org.json it rejects comments, single quotes and trailing garbage, which
 * matters for policy files that must fail closed.
 */
object Json {
    class ParseException(message: String) : Exception(message)

    private const val MAX_DEPTH = 64

    fun parse(text: String): Any? = Parser(text).document()

    fun parseOrNull(text: String): Any? = try { parse(text) } catch (_: ParseException) { null }

    fun stringify(value: Any?): String = StringBuilder().also { write(it, value) }.toString()

    @Suppress("UNCHECKED_CAST")
    fun Any?.asObject(): Map<String, Any?>? = this as? Map<String, Any?>

    fun Any?.asList(): List<Any?>? = (this as? List<*>)?.let { it as List<Any?> }

    fun Any?.asInt(default: Int = 0): Int = (this as? Number)?.toInt() ?: default

    fun Any?.asLong(default: Long = 0L): Long = (this as? Number)?.toLong() ?: default

    fun Any?.asString(default: String = ""): String = this as? String ?: default

    fun Any?.asBool(default: Boolean = false): Boolean = this as? Boolean ?: default

    private fun write(out: StringBuilder, value: Any?) {
        when (value) {
            null -> out.append("null")
            is String -> writeString(out, value)
            is Boolean -> out.append(value)
            is Int, is Long, is Short, is Byte -> out.append(value.toString())
            is Double -> out.append(if (value.isFinite()) value.toString() else "null")
            is Float -> out.append(if (value.isFinite()) value.toString() else "null")
            is Map<*, *> -> {
                out.append('{')
                var first = true
                for ((k, v) in value) {
                    if (!first) out.append(',')
                    first = false
                    writeString(out, k.toString())
                    out.append(':')
                    write(out, v)
                }
                out.append('}')
            }
            is Iterable<*> -> {
                out.append('[')
                var first = true
                for (v in value) {
                    if (!first) out.append(',')
                    first = false
                    write(out, v)
                }
                out.append(']')
            }
            else -> writeString(out, value.toString())
        }
    }

    // Also safe to embed into <script> and JavaScript source (escapes </, U+2028/9).
    private fun writeString(out: StringBuilder, s: String) {
        out.append('"')
        for ((i, c) in s.withIndex()) {
            when {
                c == '"' -> out.append("\\\"")
                c == '\\' -> out.append("\\\\")
                c == '\n' -> out.append("\\n")
                c == '\r' -> out.append("\\r")
                c == '\t' -> out.append("\\t")
                c == '/' && i > 0 && s[i - 1] == '<' -> out.append("\\/")
                c < ' ' || c == ' ' || c == ' ' ->
                    out.append("\\u").append(c.code.toString(16).padStart(4, '0'))
                else -> out.append(c)
            }
        }
        out.append('"')
    }

    private class Parser(private val s: String) {
        private var i = 0

        fun document(): Any? {
            ws()
            val value = value(0)
            ws()
            if (i != s.length) fail("зайві дані після JSON")
            return value
        }

        private fun fail(message: String): Nothing = throw ParseException("$message (позиція $i)")

        private fun ws() {
            while (i < s.length && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++
        }

        private fun value(depth: Int): Any? {
            if (depth > MAX_DEPTH) fail("завелика вкладеність")
            if (i >= s.length) fail("несподіваний кінець")
            return when (val c = s[i]) {
                '{' -> obj(depth)
                '[' -> arr(depth)
                '"' -> str()
                't' -> literal("true", true)
                'f' -> literal("false", false)
                'n' -> literal("null", null)
                else -> if (c == '-' || c in '0'..'9') num() else fail("неочікуваний символ '$c'")
            }
        }

        private fun literal(word: String, result: Any?): Any? {
            if (!s.startsWith(word, i)) fail("очікувалось $word")
            i += word.length
            return result
        }

        private fun obj(depth: Int): Map<String, Any?> {
            val map = LinkedHashMap<String, Any?>()
            i++
            ws()
            if (i < s.length && s[i] == '}') { i++; return map }
            while (true) {
                ws()
                if (i >= s.length || s[i] != '"') fail("очікувався ключ")
                val key = str()
                ws()
                if (i >= s.length || s[i] != ':') fail("очікувалось ':'")
                i++
                ws()
                map[key] = value(depth + 1)
                ws()
                if (i >= s.length) fail("незакритий об'єкт")
                when (s[i++]) {
                    ',' -> continue
                    '}' -> return map
                    else -> fail("очікувалось ',' або '}'")
                }
            }
        }

        private fun arr(depth: Int): List<Any?> {
            val list = ArrayList<Any?>()
            i++
            ws()
            if (i < s.length && s[i] == ']') { i++; return list }
            while (true) {
                ws()
                list.add(value(depth + 1))
                ws()
                if (i >= s.length) fail("незакритий масив")
                when (s[i++]) {
                    ',' -> continue
                    ']' -> return list
                    else -> fail("очікувалось ',' або ']'")
                }
            }
        }

        private fun str(): String {
            val sb = StringBuilder()
            i++ // opening quote
            while (true) {
                if (i >= s.length) fail("незакритий рядок")
                val c = s[i++]
                when {
                    c == '"' -> return sb.toString()
                    c < ' ' -> fail("керуючий символ у рядку")
                    c == '\\' -> {
                        if (i >= s.length) fail("незавершене екранування")
                        when (val e = s[i++]) {
                            '"', '\\', '/' -> sb.append(e)
                            'b' -> sb.append('\b')
                            'f' -> sb.append('\u000C')
                            'n' -> sb.append('\n')
                            'r' -> sb.append('\r')
                            't' -> sb.append('\t')
                            'u' -> {
                                if (i + 4 > s.length) fail("некоректний \\u")
                                val code = s.substring(i, i + 4).toIntOrNull(16) ?: fail("некоректний \\u")
                                sb.append(code.toChar())
                                i += 4
                            }
                            else -> fail("невідоме екранування")
                        }
                    }
                    else -> sb.append(c)
                }
            }
        }

        private fun num(): Any {
            val start = i
            if (s[i] == '-') i++
            if (i >= s.length) fail("некоректне число")
            if (s[i] == '0') i++
            else if (s[i] in '1'..'9') while (i < s.length && s[i] in '0'..'9') i++
            else fail("некоректне число")
            var integral = true
            if (i < s.length && s[i] == '.') {
                integral = false
                i++
                val digits = i
                while (i < s.length && s[i] in '0'..'9') i++
                if (i == digits) fail("некоректне число")
            }
            if (i < s.length && (s[i] == 'e' || s[i] == 'E')) {
                integral = false
                i++
                if (i < s.length && (s[i] == '+' || s[i] == '-')) i++
                val digits = i
                while (i < s.length && s[i] in '0'..'9') i++
                if (i == digits) fail("некоректне число")
            }
            val text = s.substring(start, i)
            return if (integral) text.toLongOrNull() ?: text.toDouble() else text.toDouble()
        }
    }
}
