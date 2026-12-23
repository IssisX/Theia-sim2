package com.issisx.theia

import android.app.ForegroundServiceStartNotAllowedException
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.graphics.drawable.Icon
import android.os.PowerManager
import android.util.Log
import com.issisx.theia.ui.awayText
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch

/**
 * Keeps a run going while the app is out of sight, behind one silent notification that shows how far it is.
 * When the run has ended by itself the service stays, without holding the phone awake: otherwise Android would
 * soon close the app and the result would be gone before anyone has seen it.
 */
class RunService : Service() {
    private val scope = MainScope()
    private val model by lazy { (application as TheiaApp).model }
    private val notices by lazy { getSystemService(NotificationManager::class.java) }
    private val awake by lazy {
        getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "theia:run").apply {
            setReferenceCounted(false)
        }
    }
    private var following = false
    private var stopped = false
    private var swipedAway = false
    private var shown = ""

    override fun onBind(intent: Intent?) = null

    override fun onCreate() {
        super.onCreate()
        val channel = NotificationChannel(CHANNEL, "Run in the background", NotificationManager.IMPORTANCE_LOW)
        channel.setShowBadge(false)
        notices.createNotificationChannel(channel)
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            STOP -> {
                stopped = true
                model.pause()
                if (!following) finish()
            }
            SWIPED -> if (following) swipedAway = true else finish()
            else -> {
                // Android insists on this for every start, also when the app is already back on screen.
                startForeground(NOTICE, notice(awayText(model.state.value.telemetry.hours), going = true), ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE)
                stopped = false
                swipedAway = false
                if (!following) follow()
            }
        }
        return START_NOT_STICKY
    }

    private fun follow() {
        following = true
        shown = ""
        scope.launch {
            // Back on screen the app needs no service, whatever the run is doing.
            launch {
                model.away.first { !it }
                finish()
            }
            model.followAway { hours ->
                awake.acquire(60_000)  // renewed every second, so a mishap cannot keep the phone awake
                val text = awayText(hours)
                if (text != shown && !swipedAway) notices.notify(NOTICE, notice(text, going = true))
                if (text != shown) Log.i("theia", "In the background: $text")
                shown = text
            }
            following = false
            awake.release()
            val state = model.state.value
            if (stopped || state.fatalError != null) finish()
            else notices.notify(NOTICE, notice("${awayText(state.telemetry.hours)}. Tap to watch.", going = false))
        }
    }

    private fun finish() {
        stopForeground(STOP_FOREGROUND_REMOVE)
        stopSelf()
    }

    override fun onDestroy() {
        super.onDestroy()
        scope.cancel()
        if (awake.isHeld) awake.release()
    }

    private fun notice(text: String, going: Boolean): Notification {
        val open = Intent(this, MainActivity::class.java).setAction(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        val builder = Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_run)
            .setContentTitle(if (going) "Simulating" else "Simulation done")
            .setContentText(text)
            .setContentIntent(PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE))
            .setDeleteIntent(toSelf(SWIPED))
            .setOnlyAlertOnce(true)
            .setOngoing(going)
            .setShowWhen(false)
            .setCategory(if (going) Notification.CATEGORY_PROGRESS else Notification.CATEGORY_STATUS)
        if (going) builder.addAction(Notification.Action.Builder(null as Icon?, "Stop", toSelf(STOP)).build())
        return builder.build()
    }

    private fun toSelf(action: String) =
        PendingIntent.getService(this, 0, Intent(this, RunService::class.java).setAction(action), PendingIntent.FLAG_IMMUTABLE)

    companion object {
        private const val CHANNEL = "run"
        private const val NOTICE = 1
        private const val STOP = "stop"
        private const val SWIPED = "swiped"

        /** Call while the app is just leaving the screen; Android does not allow it later. */
        fun start(context: Context) {
            try {
                context.startForegroundService(Intent(context, RunService::class.java))
            } catch (e: ForegroundServiceStartNotAllowedException) {
                Log.w("theia", "The run waits until the app is back", e)
                (context.applicationContext as TheiaApp).model.comeBack()
            }
        }
    }
}
