package com.dmmstudio.dmu.core

import kotlin.math.max
import kotlin.math.min

/**
 * Підгонка власного фону (спільні правила з Windows: `theme::renderBackground`, CSS `background-position`).
 * Чиста логіка без Android: розміщення, розпізнавання формату за вмістом, перевірка імен файлів бібліотеки.
 */
object BackgroundFit {
    val modes: List<String> = listOf("cover", "contain", "stretch", "center")

    /** Імена файлів бібліотеки: лише `bg_<мілісекунди>.<jpg|png|gif|webp>` — жодних шляхів. */
    private val namePattern = Regex("^bg_[0-9]{10,17}\\.(jpg|png|gif|webp)$")
    fun isValidName(name: String): Boolean = namePattern.matches(name)

    const val MAX_LIBRARY_ITEMS = 40
    /** Анімація зберігається як є до цього розміру; більша — лише перший кадр. */
    const val MAX_ANIMATED_BYTES = 12 * 1024 * 1024

    data class Placement(val left: Float, val top: Float, val width: Float, val height: Float)

    /** Де малювати зображення `srcW×srcH` у полі `targetW×targetH`. zoom 100..300, зсув 0..100 (%). */
    fun layout(srcW: Int, srcH: Int, targetW: Int, targetH: Int, fit: String, zoom: Int, posX: Int, posY: Int): Placement {
        if (srcW <= 0 || srcH <= 0 || targetW <= 0 || targetH <= 0) return Placement(0f, 0f, targetW.toFloat(), targetH.toFloat())
        val sw = srcW.toFloat()
        val sh = srcH.toFloat()
        val tw = targetW.toFloat()
        val th = targetH.toFloat()
        var w = sw
        var h = sh
        when (fit) {
            "contain" -> { val k = min(tw / sw, th / sh); w = sw * k; h = sh * k }
            "stretch" -> { w = tw; h = th }
            "center" -> Unit
            else -> { val k = max(tw / sw, th / sh); w = sw * k; h = sh * k }
        }
        val z = zoom.coerceIn(100, 300) / 100f
        w *= z
        h *= z
        return Placement(
            left = (tw - w) * posX.coerceIn(0, 100) / 100f,
            top = (th - h) * posY.coerceIn(0, 100) / 100f,
            width = w,
            height = h,
        )
    }

    /** Формат за вмістом: "jpg" | "png" | "gif" | "webp" або null. */
    fun kind(b: ByteArray): String? {
        if (b.size < 16) return null
        fun u(i: Int) = b[i].toInt() and 0xFF
        return when {
            u(0) == 0xFF && u(1) == 0xD8 -> "jpg"
            u(0) == 0x89 && b.copyOfRange(1, 4).contentEquals("PNG".toByteArray()) -> "png"
            String(b, 0, 6, Charsets.ISO_8859_1).let { it == "GIF87a" || it == "GIF89a" } -> "gif"
            String(b, 0, 4, Charsets.ISO_8859_1) == "RIFF" && String(b, 8, 4, Charsets.ISO_8859_1) == "WEBP" -> "webp"
            else -> null
        }
    }

    fun isAnimated(b: ByteArray): Boolean = when (kind(b)) {
        "gif" -> gifFrames(b) > 1
        "webp" -> String(b, 12, 4, Charsets.ISO_8859_1) == "VP8X" && b.size > 20 && (b[20].toInt() and 0x02) != 0
        "png" -> {
            val text = String(b, 0, min(b.size, 65_536), Charsets.ISO_8859_1)
            val actl = text.indexOf("acTL")
            val idat = text.indexOf("IDAT")
            actl > 0 && (idat < 0 || actl < idat)
        }
        else -> false
    }

    /** Кількість кадрів GIF (розбір блоків; пошкоджений файл дає те, що встигли порахувати). */
    private fun gifFrames(b: ByteArray): Int {
        fun u(i: Int) = b[i].toInt() and 0xFF
        if (b.size < 13) return 0
        var p = 13
        if (u(10) and 0x80 != 0) p += 3 * (1 shl ((u(10) and 7) + 1))
        var frames = 0
        fun skipSubBlocks() { while (p < b.size) { val n = u(p); p += 1 + n; if (n == 0) break } }
        while (p < b.size) {
            when (u(p)) {
                0x21 -> { p += 2; skipSubBlocks() }
                0x2C -> {
                    frames++
                    if (p + 10 > b.size) return frames
                    val flags = u(p + 9)
                    p += 10
                    if (flags and 0x80 != 0) p += 3 * (1 shl ((flags and 7) + 1))
                    p += 1  // мінімальний розмір коду LZW
                    skipSubBlocks()
                }
                0x3B -> return frames
                else -> return frames
            }
        }
        return frames
    }
}
