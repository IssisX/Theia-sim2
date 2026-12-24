package com.issisx.theia

import android.app.ForegroundServiceStartNotAllowedException
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.graphics.drawable.Icon
import android.os.PowerManager
import android.util.Log
import com.issisx.theia.engine.SimViewModel
import com.issisx.theia.model.Filing
import com.issisx.theia.model.SimUiState
import com.issisx.theia.ui.awayText
import com.issisx.theia.ui.savingText
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch

/**
 * Keeps a run going while the app is out of sight, behind one silent notification that shows how far it is and
 * comes back when it is wiped away: nothing works on unseen. Swiping the app itself away ends the run.
 * When the run has ended by itself the service stays, without holding the phone awake: otherwise Android would
 * soon close the app and the result would be gone before anyone has seen it.
 */
class RunService : Service() {
    private val scope = MainScope()
    private val app get() = application as TheiaApp
    private val notices by lazy { getSystemService(NotificationManager::class.java) }
    private val awake by lazy {
        getSystemService(PowerManager::class.java).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "theia:run").apply {
            setReferenceCounted(false)
        }
    }
    private var following = false

    override fun onBind(intent: Intent?) = null

    override fun onCreate() {
        super.onCreate()
        // Silent, but in plain sight: "low" would put it at the very end, among what nobody reads.
        val channel = NotificationChannel(CHANNEL, "Run in the background", NotificationManager.IMPORTANCE_DEFAULT)
        channel.setSound(null, null)
        channel.enableVibration(false)
        channel.setShowBadge(false)
        notices.createNotificationChannel(channel)
        notices.deleteNotificationChannel(EARLIER_CHANNEL)
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val model = app.running  // none when the app was closed just now
        when (intent?.action) {
            STOP -> {
                model?.stop()
                finish()
            }
            WIPED -> if (!following) finish()
            else -> {
                // Android insists on this for every start, also when there is nothing left to do.
                startForeground(NOTICE, notice(model?.state?.value ?: SimUiState(), going = true))
                if (model == null) finish() else if (!following) follow(model)
            }
        }
        return START_NOT_STICKY
    }

    override fun onTaskRemoved(rootIntent: Intent?) {
        Log.i("theia", "Swiped away")
        finish()  // first, or Android would start the service again if it ends the app while the run is being closed
        app.close()
    }

    private fun follow(model: SimViewModel) {
        following = true
        scope.launch {
            // Back on screen or closed, the app needs no service, whatever the run is doing.
            launch {
                model.away.first { !it }
                finish()
            }
            var shown = ""
            val ran = model.followAway { state ->
                awake.acquire(60_000)  // renewed every second, so a mishap cannot keep the phone awake
                val news = "${titleOf(state, going = true)}, ${awayText(state.telemetry.hours)}"
                if (news != shown) {
                    notices.notify(NOTICE, notice(state, going = true))
                    Log.i("theia", "In the background: $news")
                }
                shown = news
            }
            following = false
            awake.release()
            val state = model.state.value
            if (ran && state.fatalError == null) notices.notify(NOTICE, notice(state, going = false)) else finish()
        }
    }

    private fun finish() {
        scope.cancel()  // or it might still show something
        stopForeground(STOP_FOREGROUND_REMOVE)
        stopSelf()
    }

    private fun titleOf(state: SimUiState, going: Boolean): String {
        val filing = state.filing
        return if (filing is Filing.Saving) savingText(filing.progress) else if (going) "Simulating" else "Simulation done"
    }

    override fun onDestroy() {
        super.onDestroy()
        scope.cancel()
        if (awake.isHeld) awake.release()
    }

    private fun notice(state: SimUiState, going: Boolean): Notification {
        val open = Intent(this, MainActivity::class.java).setAction(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        val builder = Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_run)
            .setContentTitle(titleOf(state, going))
            .setContentText(awayText(state.telemetry.hours) + if (going) ". Swipe the app away to end it." else ". Tap to watch.")
            .setContentIntent(PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE))
            .setDeleteIntent(toSelf(WIPED))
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
        private const val CHANNEL = "running"
        private const val EARLIER_CHANNEL = "run"
        private const val NOTICE = 1
        private const val STOP = "stop"
        private const val WIPED = "wiped"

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
