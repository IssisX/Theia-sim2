package com.issisx.theia

import android.app.Application
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.ViewModelStore
import androidx.lifecycle.ViewModelStoreOwner
import com.issisx.theia.engine.SimViewModel
import com.issisx.theia.engine.saves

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
     * Ends the run and gives the memory back. That ends [RunService] too, unless a run is just being saved: without
     * the service Android could end the app halfway.
     */
    fun close() {
        running = null
        viewModelStore.clear()
        if (saves.value > 0) RunService.start(this)
    }
}
