package io.github.gianbello2007.tembed.files

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.IBinder
import io.github.gianbello2007.tembed.MainActivity
import io.github.gianbello2007.tembed.R
import io.github.gianbello2007.tembed.TEmbedApp
import io.github.gianbello2007.tembed.protocol.Transfer
import kotlin.time.Duration.Companion.milliseconds
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.conflate
import kotlinx.coroutines.launch

/** Keeps the app alive while a file is on its way, with its progress. */
class TransferService : Service() {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main)
    private val manager by lazy { getSystemService(NotificationManager::class.java) }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        manager.createNotificationChannel(
            NotificationChannel(CHANNEL, "Arquivos", NotificationManager.IMPORTANCE_LOW).apply {
                description = "O andamento dos arquivos entre o celular e o T-Embed"
            },
        )
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val transfers = (application as TEmbedApp).transfers
        try {
            startForeground(ID, notification(transfers.items.value), ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE)
        } catch (_: RuntimeException) {
            // Not allowed from here: the file goes on while the app is open.
            stopSelf()
            return START_NOT_STICKY
        }
        scope.launch {
            transfers.items.conflate().collect { items ->
                if (items.all { it.finished }) {
                    stopForeground(STOP_FOREGROUND_REMOVE)
                    stopSelf()
                } else {
                    manager.notify(ID, notification(items))
                    delay(700.milliseconds)
                }
            }
        }
        return START_NOT_STICKY
    }

    override fun onDestroy() {
        scope.cancel()
        super.onDestroy()
    }

    private fun notification(items: List<Transfer>): Notification {
        val now = items.firstOrNull { !it.finished && it.state != Transfer.State.WAITING } ?: items.firstOrNull { !it.finished }
        val left = items.count { !it.finished }
        val builder = Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_status)
            .setColor(0xFFD97757.toInt())
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setContentIntent(
                PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE),
            )
        if (now == null) return builder.setContentTitle("Arquivos").build()
        builder.setContentTitle(if (now.toBoard) "Enviando ${now.name}" else "Recebendo ${now.name}")
        val parts = listOfNotNull(
            if (now.state == Transfer.State.RECONNECTING) "Reconectando…" else null,
            if (left > 1) "mais ${left - 1} na fila" else null,
        )
        if (parts.isNotEmpty()) builder.setContentText(parts.joinToString(" · "))
        builder.setProgress(1000, if (now.size > 0) (now.done * 1000 / now.size).toInt() else 0, now.size == 0L)
        return builder.build()
    }

    companion object {
        private const val CHANNEL = "arquivos"
        private const val ID = 1

        fun start(context: Context) {
            // Refused when the app is not on the screen; nothing depends on it.
            runCatching { context.startForegroundService(Intent(context, TransferService::class.java)) }
        }
    }
}
