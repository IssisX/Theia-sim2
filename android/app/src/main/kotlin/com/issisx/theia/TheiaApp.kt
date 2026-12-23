package com.issisx.theia

import android.app.Application
import androidx.lifecycle.ViewModelProvider
import androidx.lifecycle.ViewModelStore
import androidx.lifecycle.ViewModelStoreOwner
import com.issisx.theia.engine.SimViewModel

/** Holds the simulator for the window and for [RunService], whichever of them exists. */
class TheiaApp : Application(), ViewModelStoreOwner {
    override val viewModelStore = ViewModelStore()

    val model: SimViewModel
        get() = ViewModelProvider(this, ViewModelProvider.AndroidViewModelFactory.getInstance(this))[SimViewModel::class.java]
}
