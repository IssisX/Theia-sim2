package com.issisx.theia

import android.app.Application
import android.app.ApplicationExitInfo
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.ViewModelStore
import androidx.lifecycle.ViewModelStoreOwner
import com.issisx.theia.engine.NativeEngine
import com.issisx.theia.engine.SimViewModel
import com.issisx.theia.engine.beginNotes
import com.issisx.theia.engine.saves
import java.io.File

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
        val last = beginNotes()
        val at = File(codeCacheDir, "pipelines.at")
        if (!at.exists()) return
        val crashed = last?.reason == ApplicationExitInfo.REASON_CRASH_NATIVE
        NativeEngine.note("It ended while the GPU driver translated ${at.readText()}" + if (crashed) ", in a crash" else "")
        if (crashed) File(codeCacheDir, "pipelines.crashed").appendText(at.readText() + "\n")
        at.delete()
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
