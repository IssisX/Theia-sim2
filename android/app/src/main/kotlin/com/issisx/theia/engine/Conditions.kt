package com.issisx.theia.engine

import android.content.Context
import android.os.PowerManager
import android.view.Display
import kotlinx.coroutines.delay

/** The fastest refresh rate this screen offers at its current resolution. */
internal fun Display.fastestHz(): Float {
    val now = mode
    return supportedModes
        .filter { it.physicalWidth == now.physicalWidth && it.physicalHeight == now.physicalHeight }
        .maxOfOrNull { it.refreshRate } ?: refreshRate
}

/**
 * Reports how hot Android finds the phone until canceled: at once when that changes, and every ten
 * seconds for what else the caller passes on, such as the refresh rate of the screen folded out since.
 */
internal suspend fun watchHeat(context: Context, report: (status: Int) -> Unit) {
    val power = context.getSystemService(PowerManager::class.java)
    val listener = PowerManager.OnThermalStatusChangedListener { report(it) }
    power.addThermalStatusListener(context.mainExecutor, listener)
    try {
        while (true) {
            report(power.currentThermalStatus)
            delay(10_000)
        }
    } finally {
        power.removeThermalStatusListener(listener)
    }
}
