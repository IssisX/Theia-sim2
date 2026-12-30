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
import android.os.Process
import android.util.Log
import com.issisx.theia.engine.NativeEngine
import com.issisx.theia.engine.SimViewModel
import com.issisx.theia.engine.saves
import com.issisx.theia.model.Filing
import com.issisx.theia.model.RunMode
import com.issisx.theia.model.SimUiState
import com.issisx.theia.ui.awayText
import com.issisx.theia.ui.labText
import com.issisx.theia.ui.pausedText
import com.issisx.theia.ui.pausedTitle
import com.issisx.theia.ui.savingText
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.cancel
import kotlinx.coroutines.cancelChildren
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch

/**
 * Keeps a run going while the app is out of sight, behind one silent notification that shows how far it is and
 * comes back when it is wiped away: nothing works on unseen. Swiping the app itself away stops the run.
 * When the run has ended by itself the service stays, without holding the phone awake: otherwise Android would
 * soon close the app and the result would be gone before anyone has seen it.
 * A run that is just being written to its file is finished in any case, also after the app was swiped away.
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
    private var lastStart = 0

    override fun onBind(intent: Intent?) = null

    override fun onCreate() {
        super.onCreate()
        // Silent, but in plain sight: "low" would put it at the very end, among what nobody reads.
        val channel = NotificationChannel(CHANNEL, "Run in the background", NotificationManager.IMPORTANCE_DEFAULT)
        channel.setSound(null, null)
        channel.enableVibration(false)
        channel.setShowBadge(false)
        notices.createNotificationChannel(channel)
        // This one is heard and seen: whoever has forgotten a run is told that it is there.
        notices.createNotificationChannel(NotificationChannel(ASKING, "A run has paused", NotificationManager.IMPORTANCE_HIGH))
        notices.deleteNotificationChannel(EARLIER_CHANNEL)
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        lastStart = startId
        val model = app.running  // none when the app was closed just now
        when (intent?.action) {
            STOP -> {
                model?.stop()
                finish()
            }
            WIPED -> if (!following) finish()
            CONTINUE -> if (model?.away?.value == true) {
                model.goOnAway()
                if (!following) follow(model)
            } else finish()
            else -> {
                val away = model?.takeIf { it.away.value }
                // Android insists on this for every start, also when there is nothing left to do.
                startForeground(NOTICE, if (away == null) savingNotice() else notice(away.state.value, going = true))
                if (away == null) finish() else if (!following) follow(away)
            }
        }
        return START_NOT_STICKY
    }

    override fun onTaskRemoved(rootIntent: Intent?) {
        NativeEngine.note("Swiped away")
        app.close()
        finish()
    }

    private fun follow(model: SimViewModel) {
        scope.coroutineContext.cancelChildren()  // finish() may still have waited
        following = true
        NativeEngine.note("The background service begins")
        scope.launch {
            // Back on screen or closed, the app needs no service, whatever the run is doing.
            launch {
                model.away.first { !it }
                finish()
            }
            var shown = ""
            model.followAway { state ->
                // Renewed every second, so a mishap cannot keep the phone awake. Nor does what waits for the charger:
                // that wakes the phone.
                if (state.lab.waiting == null && !state.waiting) awake.acquire(60_000) else if (awake.isHeld) awake.release()
                val news = "${titleOf(state, going = true)}, ${textOf(state)}"
                if (news != shown) {
                    notices.notify(NOTICE, notice(state, going = true))
                    Log.i("theia", "In the background: $news")
                }
                shown = news
            }
            following = false
            if (awake.isHeld) awake.release()
            val state = model.state.value
            when {
                state.fatalError != null -> finish()
                state.telemetry.mode == RunMode.PAUSED -> notices.notify(NOTICE, pausedNotice(state))
                else -> notices.notify(NOTICE, notice(state, going = false))
            }
        }
    }

    /** Ends the service, at once unless a run is just being written: without it Android could end the app halfway. */
    private fun finish() {
        scope.coroutineContext.cancelChildren()  // or it might still show something else
        following = false
        scope.launch(Dispatchers.Main.immediate) {
            while (saves.value > 0) {
                awake.acquire(60_000)
                notices.notify(NOTICE, savingNotice())
                delay(250)
            }
            NativeEngine.note("The background service ends")
            stopForeground(STOP_FOREGROUND_REMOVE)
            stopSelf(lastStart)  // not when it has just been started again: Android ends an app for that
        }
    }

    private fun titleOf(state: SimUiState, going: Boolean): String {
        val filing = state.filing
        return if (filing is Filing.Saving) savingText(filing.progress) else if (state.lab.running != null) "Night lab"
        else if (going) "Simulating" else "Simulation done"
    }

    private fun textOf(state: SimUiState) = if (state.lab.running != null) labText(state.lab, state.preview.escapeKms) else awayText(state)

    override fun onDestroy() {
        super.onDestroy()
        scope.cancel()
        if (awake.isHeld) awake.release()
        // Android ends the process of an app that is swiped away, but not of one that has a service in front.
        if (app.running == null && saves.value == 0) {
            NativeEngine.note("The app ends")
            Process.killProcess(Process.myPid())
        }
    }

    private fun notice(state: SimUiState, going: Boolean) = notice(
        titleOf(state, going),
        textOf(state) + if (going) ". Swipe the app away to end it." else ". Tap to watch.",
        going, if (going) "Stop" to STOP else null,
    )

    /** The run is at an hour where the user wants to be asked. */
    private fun pausedNotice(state: SimUiState) = notice(
        pausedTitle(state.telemetry.hours, state.params), pausedText(state.telemetry.hours, state.pauseEvery, state.params),
        going = false, "Continue" to CONTINUE, ASKING,
    )

    private fun savingNotice() = notice(
        savingText(NativeEngine.writeProgress()), if (app.running == null) "Then the app is closed." else null,
        going = true, button = null,
    )

    private fun notice(title: String, text: String?, going: Boolean, button: Pair<String, String>?, channel: String = CHANNEL): Notification {
        val open = Intent(this, MainActivity::class.java).setAction(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
        val builder = Notification.Builder(this, channel)
            .setSmallIcon(R.drawable.ic_run)
            .setContentTitle(title)
            .setContentText(text)
            .setContentIntent(PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE))
            .setDeleteIntent(toSelf(WIPED))
            .setOnlyAlertOnce(channel == CHANNEL)
            .setOngoing(going)
            .setShowWhen(false)
            .setCategory(if (going) Notification.CATEGORY_PROGRESS else Notification.CATEGORY_STATUS)
        if (button != null) builder.addAction(Notification.Action.Builder(null as Icon?, button.first, toSelf(button.second)).build())
        return builder.build()
    }

    private fun toSelf(action: String) =
        PendingIntent.getService(this, 0, Intent(this, RunService::class.java).setAction(action), PendingIntent.FLAG_IMMUTABLE)

    companion object {
        private const val CHANNEL = "running"
        private const val ASKING = "asking"
        private const val EARLIER_CHANNEL = "run"
        private const val NOTICE = 1
        private const val STOP = "stop"
        private const val CONTINUE = "continue"
        private const val WIPED = "wiped"

        /** Call while the app is just leaving the screen; Android does not allow it later. */
        fun start(context: Context) {
            try {
                context.startForegroundService(Intent(context, RunService::class.java))
            } catch (e: ForegroundServiceStartNotAllowedException) {
                NativeEngine.note("What goes on waits until the app is back: $e")
                (context.applicationContext as TheiaApp).running?.comeBack()
            }
        }
    }
}
