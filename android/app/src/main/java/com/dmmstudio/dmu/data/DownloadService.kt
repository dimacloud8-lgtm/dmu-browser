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
import com.dmmstudio.dmu.core.DownloadFormat
import com.dmmstudio.dmu.core.DownloadState
import com.dmmstudio.dmu.ui.MainActivity

/** Foreground-сервіс: тримає процес живим, поки є активні завантаження, і показує сповіщення з прогресом. */
class DownloadService : Service() {
    companion object {
        private const val CHANNEL = "downloads"
        private const val NOTIFICATION_ID = 4101

        fun start(context: Context) {
            try {
                ContextCompat.startForegroundService(context, Intent(context, DownloadService::class.java))
            } catch (_: Exception) {
                // Запуск із фону може бути заборонений системою: завантаження все одно триває, поки живе процес.
            }
        }
    }

    private val handler = Handler(Looper.getMainLooper())
    private val engine: DownloadEngine get() = (application as DmuApplication).container.downloads
    private var foregroundStarted = false

    private val tick = object : Runnable {
        override fun run() {
            val active = engine.tasks.filter { it.state.isActive }
            if (active.isEmpty()) {
                stopForegroundCompat()
                stopSelf()
                return
            }
            notify(active)
            handler.postDelayed(this, 1000)
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        ensureChannel()
        val active = engine.tasks.filter { it.state.isActive }
        val notification = build(active)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) startForeground(NOTIFICATION_ID, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC)
        else startForeground(NOTIFICATION_ID, notification)
        foregroundStarted = true
        handler.removeCallbacks(tick)
        handler.post(tick)
        return START_NOT_STICKY
    }

    /** Android 15 обмежує тривалість сервісу типу dataSync: призупиняємо завдання, їх можна відновити вручну. */
    override fun onTimeout(startId: Int, fgsType: Int) {
        engine.pauseAll()
        stopForegroundCompat()
        stopSelf()
    }

    override fun onDestroy() {
        handler.removeCallbacks(tick)
        super.onDestroy()
    }

    private fun stopForegroundCompat() {
        if (foregroundStarted) { stopForeground(STOP_FOREGROUND_REMOVE); foregroundStarted = false }
    }

    private fun ensureChannel() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
        val manager = getSystemService(NotificationManager::class.java)
        if (manager.getNotificationChannel(CHANNEL) == null)
            manager.createNotificationChannel(NotificationChannel(CHANNEL, "Завантаження", NotificationManager.IMPORTANCE_LOW))
    }

    private fun notify(active: List<com.dmmstudio.dmu.core.DownloadTask>) {
        getSystemService(NotificationManager::class.java).notify(NOTIFICATION_ID, build(active))
    }

    private fun build(active: List<com.dmmstudio.dmu.core.DownloadTask>): Notification {
        val open = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
        )
        val running = active.filter { it.state == DownloadState.Running }
        val total = running.sumOf { it.total.coerceAtLeast(0) }
        val received = running.sumOf { it.received }
        val speed = running.sumOf { it.speedBps }
        val title = if (active.size == 1) active[0].fileName else "Завантаження: ${active.size}"
        val text = buildString {
            append(DownloadFormat.size(received))
            if (total > 0) append(" з ").append(DownloadFormat.size(total))
            if (speed > 0) append(" · ").append(DownloadFormat.size(speed)).append("/с")
        }
        return NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(android.R.drawable.stat_sys_download)
            .setContentTitle(title)
            .setContentText(text)
            .setContentIntent(open)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setProgress(if (total > 0) 1000 else 0, if (total > 0) ((received * 1000) / total).toInt().coerceIn(0, 1000) else 0, total <= 0)
            .build()
    }
}
