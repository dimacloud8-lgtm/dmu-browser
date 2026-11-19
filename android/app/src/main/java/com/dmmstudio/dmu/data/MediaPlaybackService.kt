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
import android.os.IBinder
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import com.dmmstudio.dmu.DmuApplication
import com.dmmstudio.dmu.ui.MainActivity

/**
 * Foreground-сервіс (mediaPlayback): тримає процес живим, поки сторінка відтворює аудіо/відео у фоні.
 * Життєвим циклом керує ViewModel (запуск при виході з застосунку, зупинка при поверненні чи завершенні відтворення).
 */
class MediaPlaybackService : Service() {
    companion object {
        private const val CHANNEL = "media"
        private const val NOTIFICATION_ID = 4103
        private const val ACTION_STOP = "com.dmmstudio.dmu.media.STOP"
        private const val EXTRA_TITLE = "title"

        fun start(context: Context, title: String) {
            try {
                ContextCompat.startForegroundService(
                    context, Intent(context, MediaPlaybackService::class.java).putExtra(EXTRA_TITLE, title.take(120))
                )
            } catch (_: Exception) {
                // Запуск із фону заборонений: відтворення триває, поки живе процес.
            }
        }

        fun stop(context: Context) {
            context.stopService(Intent(context, MediaPlaybackService::class.java))
        }
    }

    private var title = ""

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) {
            (application as DmuApplication).container.stopBackgroundMedia?.invoke()
            stopForeground(STOP_FOREGROUND_REMOVE)
            stopSelf()
            return START_NOT_STICKY
        }
        title = intent?.getStringExtra(EXTRA_TITLE).orEmpty().ifBlank { title }
        ensureChannel()
        val notification = build()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) startForeground(NOTIFICATION_ID, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK)
        else startForeground(NOTIFICATION_ID, notification)
        return START_NOT_STICKY
    }

    /** Android 15 обмежує тривалість; завершуємо відтворення, щоб система не примусила зупинитися. */
    override fun onTimeout(startId: Int, fgsType: Int) {
        (application as DmuApplication).container.stopBackgroundMedia?.invoke()
        stopForeground(STOP_FOREGROUND_REMOVE)
        stopSelf()
    }

    private fun ensureChannel() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
        val manager = getSystemService(NotificationManager::class.java)
        if (manager.getNotificationChannel(CHANNEL) == null)
            manager.createNotificationChannel(NotificationChannel(CHANNEL, "Відтворення у фоні", NotificationManager.IMPORTANCE_LOW))
    }

    private fun build(): Notification {
        val open = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )
        val stop = PendingIntent.getService(
            this, 1, Intent(this, MediaPlaybackService::class.java).setAction(ACTION_STOP),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )
        return NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(android.R.drawable.ic_media_play)
            .setContentTitle("Відтворення у фоні")
            .setContentText(title.ifBlank { "DMU Browser" })
            .setContentIntent(open)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .addAction(0, "Зупинити", stop)
            .build()
    }
}
