package com.dmmstudio.dmu.core

import com.dmmstudio.dmu.core.Json.asBool
import com.dmmstudio.dmu.core.Json.asObject
import com.dmmstudio.dmu.core.Json.asString
import kotlin.math.abs

enum class GestureKind { SwipeLeft, SwipeRight, SwipeUp, SwipeDown, DoubleTap }

enum class GestureAction { None, Back, Forward, NewTab, CloseTab, Reload, NextTab, PreviousTab, Home, ShowTabs }

/** User-editable binding of gestures to browser actions. */
data class GestureConfig(val enabled: Boolean, val bindings: Map<GestureKind, GestureAction>) {
    companion object {
        val DEFAULT = GestureConfig(
            true,
            mapOf(
                GestureKind.SwipeRight to GestureAction.Back, GestureKind.SwipeLeft to GestureAction.Forward,
                GestureKind.SwipeDown to GestureAction.NewTab, GestureKind.DoubleTap to GestureAction.CloseTab,
                GestureKind.SwipeUp to GestureAction.ShowTabs,
            ),
        )

        fun fromJson(text: String): GestureConfig {
            val o = Json.parseOrNull(text).asObject() ?: return DEFAULT
            val raw = o["bindings"].asObject() ?: return DEFAULT.copy(enabled = o["enabled"].asBool(true))
            val bindings = GestureKind.entries.associateWith { kind ->
                GestureAction.entries.firstOrNull { it.name == raw[kind.name].asString() } ?: DEFAULT.bindings.getValue(kind)
            }
            return GestureConfig(o["enabled"].asBool(true), bindings)
        }
    }

    fun actionFor(kind: GestureKind): GestureAction = if (enabled) bindings[kind] ?: GestureAction.None else GestureAction.None

    fun with(kind: GestureKind, action: GestureAction): GestureConfig = copy(bindings = bindings + (kind to action))

    fun toJson(): String = Json.stringify(mapOf("enabled" to enabled, "bindings" to bindings.mapKeys { it.key.name }.mapValues { it.value.name }))
}

/** Pure recognition of swipes and double taps from raw pointer data (pixels, milliseconds). */
object GestureRecognizer {
    const val MAX_SWIPE_MS = 700L
    const val DOUBLE_TAP_MS = 300L
    const val DIRECTION_RATIO = 1.8f

    /** A swipe needs a dominant axis (at least [DIRECTION_RATIO]x the other), enough distance and a short duration. */
    fun swipe(dx: Float, dy: Float, durationMs: Long, minDistance: Float): GestureKind? {
        if (durationMs !in 1..MAX_SWIPE_MS) return null
        val ax = abs(dx)
        val ay = abs(dy)
        return when {
            ax >= minDistance && ax >= ay * DIRECTION_RATIO -> if (dx < 0) GestureKind.SwipeLeft else GestureKind.SwipeRight
            ay >= minDistance && ay >= ax * DIRECTION_RATIO -> if (dy < 0) GestureKind.SwipeUp else GestureKind.SwipeDown
            else -> null
        }
    }

    fun isDoubleTap(firstUpMs: Long, secondDownMs: Long, dx: Float, dy: Float, slop: Float): Boolean =
        secondDownMs - firstUpMs in 0..DOUBLE_TAP_MS && dx * dx + dy * dy <= slop * slop
}
