package com.dmmstudio.dmu.data

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import com.dmmstudio.dmu.DmuApplication
import com.dmmstudio.dmu.ui.MainActivity

/** Foreground-сервіс (mediaPlayback): озвучення триває при згорнутому застосунку; у сповіщенні — пауза/зупинка. */
class SpeechService : Service() {
    companion object {
        private const val CHANNEL = "speech"
        private const val NOTIFICATION_ID = 4102
        private const val ACTION_TOGGLE = "com.dmmstudio.dmu.speech.TOGGLE"
        private const val ACTION_STOP = "com.dmmstudio.dmu.speech.STOP"

        fun start(context: Context) {
            try {
                ContextCompat.startForegroundService(context, Intent(context, SpeechService::class.java))
            } catch (_: Exception) {
                // Запуск із фону заборонений: озвучення триває, поки живе процес.
            }
        }
    }

    private val handler = Handler(Looper.getMainLooper())
    private val engine: SpeechEngine get() = (application as DmuApplication).container.speech
    private var foregroundStarted = false

    private val tick = object : Runnable {
        override fun run() {
            if (!engine.isActive) return finish()
            getSystemService(NotificationManager::class.java).notify(NOTIFICATION_ID, build())
            handler.postDelayed(this, 1000)
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_TOGGLE -> engine.toggle()
            ACTION_STOP -> engine.stop()
        }
        if (!engine.isActive) { finish(); return START_NOT_STICKY }
        ensureChannel()
        val notification = build()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) startForeground(NOTIFICATION_ID, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK)
        else startForeground(NOTIFICATION_ID, notification)
        foregroundStarted = true
        handler.removeCallbacks(tick)
        handler.postDelayed(tick, 1000)
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        handler.removeCallbacks(tick)
        super.onDestroy()
    }

    private fun finish() {
        handler.removeCallbacks(tick)
        if (foregroundStarted) { stopForeground(STOP_FOREGROUND_REMOVE); foregroundStarted = false }
        stopSelf()
    }

    private fun ensureChannel() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
        val manager = getSystemService(NotificationManager::class.java)
        if (manager.getNotificationChannel(CHANNEL) == null)
            manager.createNotificationChannel(NotificationChannel(CHANNEL, "Озвучення сторінок", NotificationManager.IMPORTANCE_LOW))
    }

    private fun action(action: String, requestCode: Int): PendingIntent = PendingIntent.getService(
        this, requestCode, Intent(this, SpeechService::class.java).setAction(action), PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
    )

    private fun build(): Notification {
        val open = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )
        val playing = engine.mode == SpeechEngine.Mode.Playing
        return NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(android.R.drawable.ic_lock_silent_mode_off)
            .setContentTitle(engine.title.ifBlank { "Озвучення сторінки" })
            .setContentText(if (playing) "Читання: ${engine.index + 1} з ${engine.count}" else "Пауза")
            .setContentIntent(open)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .addAction(0, if (playing) "Пауза" else "Продовжити", action(ACTION_TOGGLE, 1))
            .addAction(0, "Стоп", action(ACTION_STOP, 2))
            .build()
    }
}
