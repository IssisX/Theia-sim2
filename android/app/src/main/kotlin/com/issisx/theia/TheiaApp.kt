package com.issisx.theia

import android.app.Application
import android.app.ApplicationExitInfo
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.ViewModelStore
import androidx.lifecycle.ViewModelStoreOwner
import com.issisx.theia.engine.NativeEngine
import com.issisx.theia.engine.SimViewModel
import com.issisx.theia.engine.beginNotes
import com.issisx.theia.engine.saves
import java.io.File
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch

/** Holds the simulator for the window and for [RunService], whichever of them exists. */
class TheiaApp : Application(), ViewModelStoreOwner {
    override val viewModelStore = ViewModelStore()

    /** The simulator, or null when nobody has opened the app since it was closed. */
    var running: SimViewModel? = null
        private set

    /** The simulator, started if need be. */
    val model: SimViewModel
        get() = running
            ?: ViewModelProvider(this, ViewModelProvider.AndroidViewModelFactory.getInstance(this))[SimViewModel::class.java]
                .also { running = it }

    /**
     * The engine notes which shader the GPU driver is translating. If the app has crashed since, it was the driver that
     * did, and the engine must go around that shader. Android clears the folder when the app or the driver is updated.
     */
    override fun onCreate() {
        super.onCreate()
        registerReceiver(goingOff, IntentFilter(Intent.ACTION_SHUTDOWN))
        val last = beginNotes()
        val at = File(codeCacheDir, "pipelines.at")
        if (!at.exists()) return
        val crashed = last?.reason == ApplicationExitInfo.REASON_CRASH_NATIVE
        NativeEngine.note("It ended while the GPU driver translated ${at.readText()}" + if (crashed) ", in a crash" else "")
        if (crashed) File(codeCacheDir, "pipelines.crashed").appendText(at.readText() + "\n")
        at.delete()
    }

    /** The phone restarts, maybe at night for an update. The run goes into its file; Android waits ten seconds for that. */
    private val goingOff = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            val waiting = goAsync()
            NativeEngine.note("The phone goes off")
            running?.stop(andKeep = true)
            MainScope().launch {
                saves.first { it == 0 }
                waiting.finish()
            }
        }
    }

    /**
     * Stops the run and gives the memory back. That ends [RunService] too, as soon as the run is in its file: without
     * the service Android could end the app halfway.
     */
    fun close() {
        NativeEngine.note("Closed")
        running = null
        viewModelStore.clear()
        if (saves.value > 0) RunService.start(this)
    }
}
