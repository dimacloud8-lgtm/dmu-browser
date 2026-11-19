package com.dmmstudio.dmu.core

import kotlin.math.abs
import kotlin.math.roundToInt

enum class VideoGesture { None, Brightness, Volume, Seek }

/** Розпізнавання жестів у повноекранному відео: ліва половина — яскравість, права — гучність, горизонталь — перемотування. */
object VideoGestures {
    /** Видима частка висоти екрана, що відповідає зміні рівня від 0 до 100 %. */
    private const val LEVEL_SPAN = 0.8f
    private const val AXIS_RATIO = 1.3f
    const val SEEK_SPAN_SECONDS = 120

    fun classify(startX: Float, dx: Float, dy: Float, width: Float, slop: Float): VideoGesture {
        val ax = abs(dx)
        val ay = abs(dy)
        if (maxOf(ax, ay) < slop) return VideoGesture.None
        return when {
            ax > ay * AXIS_RATIO -> VideoGesture.Seek
            ay > ax * AXIS_RATIO -> if (startX < width / 2f) VideoGesture.Brightness else VideoGesture.Volume
            else -> VideoGesture.None     // діагональ: чекаємо, поки напрямок стане очевидним
        }
    }

    /** Рух пальця вгору збільшує рівень. Результат у 0..1. */
    fun levelAfterDrag(start: Float, dyPx: Float, heightPx: Float): Float =
        if (heightPx <= 0f) start else (start - dyPx / (heightPx * LEVEL_SPAN)).coerceIn(0f, 1f)

    /** Ширина екрана відповідає [SEEK_SPAN_SECONDS] секундам; результат кратний 1 с. */
    fun seekSeconds(dxPx: Float, widthPx: Float): Int =
        if (widthPx <= 0f) 0 else (dxPx / widthPx * SEEK_SPAN_SECONDS).roundToInt().coerceIn(-SEEK_SPAN_SECONDS, SEEK_SPAN_SECONDS)

    fun formatSeek(seconds: Int): String = if (seconds >= 0) "+$seconds с" else "−${-seconds} с"

    fun percent(level: Float): Int = (level.coerceIn(0f, 1f) * 100).roundToInt()
}
