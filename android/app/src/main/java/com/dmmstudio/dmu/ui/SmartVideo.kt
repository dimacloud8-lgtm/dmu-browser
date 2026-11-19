package com.dmmstudio.dmu.ui

import android.app.Activity
import android.app.PictureInPictureParams
import android.content.Context
import android.content.ContextWrapper
import android.content.pm.PackageManager
import android.graphics.Color
import android.graphics.drawable.GradientDrawable
import android.media.AudioManager
import android.os.Build
import android.provider.Settings as AndroidSettings
import android.util.Rational
import android.util.TypedValue
import android.view.Gravity
import android.view.MotionEvent
import android.view.View
import android.view.ViewConfiguration
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.TextView
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.core.VideoGesture
import com.dmmstudio.dmu.core.VideoGestures

private tailrec fun Context.findActivity(): Activity? = when (this) {
    is Activity -> this
    is ContextWrapper -> baseContext.findActivity()
    else -> null
}

/** Переводить застосунок у «картинка в картинці». Повертає false, якщо система цього не дозволяє. */
fun enterPictureInPicture(activity: Activity, vm: BrowserViewModel): Boolean {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return false
    if (!activity.packageManager.hasSystemFeature(PackageManager.FEATURE_PICTURE_IN_PICTURE)) return false
    vm.pipRequested = true
    return try {
        activity.enterPictureInPictureMode(PictureInPictureParams.Builder().setAspectRatio(Rational(16, 9)).build())
    } catch (_: IllegalStateException) {
        vm.pipRequested = false
        false
    }
}

/**
 * Контейнер повноекранного відео (view від WebView). Вертикальні свайпи: ліворуч — яскравість, праворуч — гучність;
 * горизонтальний — перемотування (застосовується при відпусканні). Дотики без руху проходять до відео без змін.
 */
class VideoGestureLayout(
    context: Context,
    private val onSeek: (Int) -> Unit,
    private val onPip: () -> Unit,
) : FrameLayout(context) {
    var gesturesEnabled = true
    var pipVisible: Boolean
        get() = pipButton.visibility == View.VISIBLE
        set(value) { pipButton.visibility = if (value) View.VISIBLE else View.GONE }

    private val slop = ViewConfiguration.get(context).scaledTouchSlop.toFloat()
    private val audio = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    private val window get() = context.findActivity()?.window

    private val hud = TextView(context).apply {
        setTextColor(Color.WHITE)
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 18f)
        setPadding(dp(16), dp(8), dp(16), dp(8))
        background = GradientDrawable().apply { setColor(0xAA000000.toInt()); cornerRadius = dp(12).toFloat() }
        visibility = View.GONE
    }
    private val pipButton = TextView(context).apply {
        text = "⧉"
        setTextColor(Color.WHITE)
        setTextSize(TypedValue.COMPLEX_UNIT_SP, 20f)
        setPadding(dp(14), dp(8), dp(14), dp(8))
        background = GradientDrawable().apply { setColor(0x66000000); cornerRadius = dp(18).toFloat() }
        setOnClickListener { onPip() }
        visibility = View.GONE
    }

    private var startX = 0f
    private var startY = 0f
    private var gesture = VideoGesture.None
    private var startLevel = 0f
    private var seekSeconds = 0
    private val hideHud = Runnable { hud.visibility = View.GONE }

    init {
        setBackgroundColor(Color.BLACK)
        addView(hud, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, Gravity.CENTER))
        addView(pipButton, LayoutParams(LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT, Gravity.TOP or Gravity.END).apply {
            setMargins(0, dp(24), dp(16), 0)
        })
    }

    private fun dp(value: Int) = TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value.toFloat(), resources.displayMetrics).toInt()

    override fun onInterceptTouchEvent(ev: MotionEvent): Boolean {
        if (!gesturesEnabled) return false
        when (ev.actionMasked) {
            MotionEvent.ACTION_DOWN -> { startX = ev.x; startY = ev.y; gesture = VideoGesture.None }
            MotionEvent.ACTION_MOVE -> if (gesture == VideoGesture.None && ev.pointerCount == 1) {
                val g = VideoGestures.classify(startX, ev.x - startX, ev.y - startY, width.toFloat(), slop)
                if (g != VideoGesture.None) { begin(g); return true }
            }
        }
        return false
    }

    override fun onTouchEvent(ev: MotionEvent): Boolean {
        if (gesture == VideoGesture.None) return false
        when (ev.actionMasked) {
            MotionEvent.ACTION_MOVE -> update(ev.x - startX, ev.y - startY)
            MotionEvent.ACTION_UP -> finish(apply = true)
            MotionEvent.ACTION_CANCEL -> finish(apply = false)
        }
        return true
    }

    private fun begin(g: VideoGesture) {
        gesture = g
        seekSeconds = 0
        startLevel = when (g) {
            VideoGesture.Brightness -> currentBrightness()
            VideoGesture.Volume -> audio.getStreamVolume(AudioManager.STREAM_MUSIC).toFloat() / audio.getStreamMaxVolume(AudioManager.STREAM_MUSIC).coerceAtLeast(1)
            else -> 0f
        }
    }

    private fun update(dx: Float, dy: Float) {
        when (gesture) {
            VideoGesture.Brightness -> {
                val level = VideoGestures.levelAfterDrag(startLevel, dy, height.toFloat())
                window?.let { w -> w.attributes = w.attributes.apply { screenBrightness = level.coerceAtLeast(0.02f) } }
                show("Яскравість ${VideoGestures.percent(level)}%")
            }
            VideoGesture.Volume -> {
                val level = VideoGestures.levelAfterDrag(startLevel, dy, height.toFloat())
                val max = audio.getStreamMaxVolume(AudioManager.STREAM_MUSIC)
                audio.setStreamVolume(AudioManager.STREAM_MUSIC, Math.round(level * max), 0)
                show("Гучність ${VideoGestures.percent(level)}%")
            }
            VideoGesture.Seek -> {
                seekSeconds = VideoGestures.seekSeconds(dx, width.toFloat())
                show(VideoGestures.formatSeek(seekSeconds))
            }
            VideoGesture.None -> Unit
        }
    }

    private fun finish(apply: Boolean) {
        if (gesture == VideoGesture.Seek && apply && seekSeconds != 0) onSeek(seekSeconds)
        gesture = VideoGesture.None
        hud.removeCallbacks(hideHud)
        hud.postDelayed(hideHud, 700)
    }

    private fun show(text: String) {
        hud.text = text
        hud.visibility = View.VISIBLE
        hud.removeCallbacks(hideHud)
    }

    private fun currentBrightness(): Float {
        val set = window?.attributes?.screenBrightness ?: WindowManager.LayoutParams.BRIGHTNESS_OVERRIDE_NONE
        if (set >= 0f) return set
        return try {
            AndroidSettings.System.getInt(context.contentResolver, AndroidSettings.System.SCREEN_BRIGHTNESS) / 255f
        } catch (_: Exception) {
            0.5f
        }
    }

    /** Яскравість, змінена жестом, діє лише поки відео на весь екран. */
    override fun onDetachedFromWindow() {
        window?.let { w -> w.attributes = w.attributes.apply { screenBrightness = WindowManager.LayoutParams.BRIGHTNESS_OVERRIDE_NONE } }
        hud.removeCallbacks(hideHud)
        super.onDetachedFromWindow()
    }
}
