package com.issisx.theia

import android.app.Application
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.ViewModelStore
import androidx.lifecycle.ViewModelStoreOwner
import com.issisx.theia.engine.SimViewModel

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

    /** Ends the run, and with it [RunService], and gives the memory back. */
    fun close() {
        running = null
        viewModelStore.clear()
    }
}
