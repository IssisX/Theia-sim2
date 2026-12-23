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
 * Reports how hot the phone is until canceled: at once when the thermal status changes, and
 * every ten seconds the forecast headroom, which warns before throttling starts.
 */
internal suspend fun watchHeat(context: Context, report: (status: Int, headroom: Float) -> Unit) {
    val power = context.getSystemService(PowerManager::class.java)
    var status = power.currentThermalStatus
    var headroom = 0f
    val listener = PowerManager.OnThermalStatusChangedListener {
        status = it
        report(status, headroom)
    }
    power.addThermalStatusListener(context.mainExecutor, listener)
    try {
        while (true) {
            headroom = power.getThermalHeadroom(10).let { if (it.isNaN()) 0f else it }
            report(status, headroom)
            delay(10_000)
        }
    } finally {
        power.removeThermalStatusListener(listener)
    }
}
