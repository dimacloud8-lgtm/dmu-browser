package com.dmmstudio.dmu.ui

import android.content.Context
import android.os.PowerManager
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.State
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.platform.LocalContext
import kotlin.math.PI
import kotlin.math.sin
import kotlin.random.Random

private val TAU: Float = (2 * PI).toFloat()
private const val CYCLE_MS = 30_000
private const val STILL_PHASE = 0.25f

/**
 * Animated start-page backgrounds drawn on a Canvas (no assets, no network).
 * Every motion is an integer number of cycles per [CYCLE_MS], so the loop has no visible seam.
 * With "remove animations" or battery saver on, a still frame is drawn instead.
 */
@Composable
fun AnimatedBackground(id: String, modifier: Modifier = Modifier) {
    val context = LocalContext.current
    val animate = remember { animationsAllowed(context) }
    val phase: State<Float> = if (animate) {
        rememberInfiniteTransition(label = "dmu-background").animateFloat(
            initialValue = 0f,
            targetValue = 1f,
            animationSpec = infiniteRepeatable(tween(durationMillis = CYCLE_MS, easing = LinearEasing), RepeatMode.Restart),
            label = "phase",
        )
    } else remember { mutableStateOf(STILL_PHASE) }

    Canvas(modifier.fillMaxSize()) {
        val t = phase.value // read inside the draw scope: only drawing is invalidated each frame
        when (id) {
            "anim_aurora" -> drawAurora(t)
            "anim_stars" -> drawStars(t)
            "anim_grid" -> drawGrid(t)
            "anim_waves" -> drawWaves(t)
        }
    }
}

private fun animationsAllowed(context: Context): Boolean {
    val scale = runCatching {
        android.provider.Settings.Global.getFloat(context.contentResolver, android.provider.Settings.Global.ANIMATOR_DURATION_SCALE, 1f)
    }.getOrDefault(1f)
    val powerSave = (context.getSystemService(Context.POWER_SERVICE) as? PowerManager)?.isPowerSaveMode == true
    return scale > 0f && !powerSave
}

private fun DrawScope.drawAurora(t: Float) {
    drawRect(Brush.verticalGradient(listOf(Color(0xFF050B1A), Color(0xFF0A1F2E))))
    val ribbons = listOf(Color(0xFF1DE9B6) to 0.24f, Color(0xFF7C4DFF) to 0.42f, Color(0xFF00B0FF) to 0.60f)
    val steps = 40
    val band = size.height * 0.24f
    ribbons.forEachIndexed { i, (color, level) ->
        val direction = if (i % 2 == 0) 1f else -1f
        val base = size.height * level
        val amplitude = size.height * 0.07f
        val upper = List(steps + 1) { k ->
            val x = size.width * k / steps
            Offset(x, base + sin(x / size.width * TAU * (1.3f + 0.4f * i) + direction * t * TAU * (i + 1) + i) * amplitude)
        }
        val path = Path().apply {
            moveTo(upper.first().x, upper.first().y)
            upper.drop(1).forEach { lineTo(it.x, it.y) }
            upper.asReversed().forEach { lineTo(it.x, it.y + band) }
            close()
        }
        drawPath(
            path,
            Brush.verticalGradient(
                0f to Color.Transparent, 0.5f to color.copy(alpha = 0.6f), 1f to Color.Transparent,
                startY = base - amplitude, endY = base + band + amplitude,
            ),
        )
    }
    drawStarField(t, count = 30, seed = 7, radiusDp = 0.8f, speed = 0)
}

private fun DrawScope.drawStars(t: Float) {
    drawRect(Brush.verticalGradient(listOf(Color(0xFF020409), Color(0xFF0D1B2A))))
    drawStarField(t, count = 70, seed = 11, radiusDp = 0.7f, speed = 1)
    drawStarField(t, count = 40, seed = 23, radiusDp = 1.2f, speed = 2)
    drawStarField(t, count = 16, seed = 37, radiusDp = 1.9f, speed = 3)
}

/** [speed] = full screen heights travelled upwards per cycle (0 = fixed twinkling stars). */
private fun DrawScope.drawStarField(t: Float, count: Int, seed: Int, radiusDp: Float, speed: Int) {
    val random = Random(seed)
    repeat(count) {
        val x = random.nextFloat() * size.width
        val y0 = random.nextFloat()
        val y = (((y0 - t * speed) % 1f) + 1f) % 1f * size.height
        val twinkle = 0.55f + 0.45f * sin(TAU * (t * 3f * (speed + 1) + y0 * 7f))
        drawCircle(Color.White.copy(alpha = twinkle.coerceIn(0f, 1f)), radius = radiusDp * density, center = Offset(x, y))
    }
}

private fun DrawScope.drawGrid(t: Float) {
    val w = size.width
    val h = size.height
    val horizon = h * 0.56f
    drawRect(Color(0xFF0B0018))
    drawRect(
        Brush.verticalGradient(listOf(Color(0xFF14002B), Color(0xFF3A0850)), startY = 0f, endY = horizon),
        size = Size(w, horizon),
    )
    val radius = minOf(w, h) * 0.20f * (1f + 0.03f * sin(TAU * t * 5f))
    clipRect(0f, 0f, w, horizon) {
        drawCircle(
            Brush.verticalGradient(
                listOf(Color(0xFFFFD54F), Color(0xFFFF3EA5), Color(0xFF7C1FA6)),
                startY = horizon - 2.2f * radius, endY = horizon + radius * 0.2f,
            ),
            radius = radius, center = Offset(w / 2f, horizon - radius * 0.55f),
        )
    }
    val line = Color(0xFF19D3F3)
    for (i in -12..12) {
        drawLine(line.copy(alpha = 0.8f), Offset(w / 2f, horizon), Offset(w / 2f + i * w * 0.2f, h), strokeWidth = 1.5f * density)
    }
    val rows = 14
    val shift = (t * 10f) % 1f // ten line spacings per cycle: lines glide towards the viewer
    for (k in 0 until rows) {
        val p = (k + shift) / rows
        val y = horizon + (h - horizon) * p * p
        drawLine(line.copy(alpha = 0.15f + 0.85f * p), Offset(0f, y), Offset(w, y), strokeWidth = (1f + 1.5f * p) * density)
    }
    drawLine(line, Offset(0f, horizon), Offset(w, horizon), strokeWidth = 2f * density)
}

private class Wave(val color: Color, val level: Float, val amplitude: Float, val frequency: Float, val speed: Int)

private fun DrawScope.drawWaves(t: Float) {
    drawRect(Brush.verticalGradient(listOf(Color(0xFF031B34), Color(0xFF063B63))))
    val waves = listOf(
        Wave(Color(0xFF0078C8).copy(alpha = 0.40f), 0.55f, 0.050f, 1.2f, 2),
        Wave(Color(0xFF00B0FF).copy(alpha = 0.32f), 0.65f, 0.050f, 1.7f, -3),
        Wave(Color(0xFF1DE9B6).copy(alpha = 0.28f), 0.75f, 0.045f, 2.2f, 4),
        Wave(Color(0xFFB4F0FF).copy(alpha = 0.22f), 0.85f, 0.040f, 2.8f, -5),
    )
    val steps = 48
    waves.forEachIndexed { i, wave ->
        val path = Path().apply {
            moveTo(0f, size.height)
            for (k in 0..steps) {
                val x = size.width * k / steps
                lineTo(x, size.height * wave.level + sin(x / size.width * TAU * wave.frequency + TAU * t * wave.speed + i * 1.3f) * size.height * wave.amplitude)
            }
            lineTo(size.width, size.height)
            close()
        }
        drawPath(path, wave.color)
    }
}
