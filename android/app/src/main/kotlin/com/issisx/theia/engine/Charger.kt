package com.issisx.theia.engine

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import com.issisx.theia.model.Power
import kotlinx.coroutines.awaitCancellation

/** Reports the charger and the battery until canceled: at once and on every change. */
internal suspend fun watchPower(context: Context, report: (Power) -> Unit) {
    val receiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            // A plugged phone may not be charging, because it is full or spares its battery. The cable is what counts.
            val plugged = intent.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0
            val level = intent.getIntExtra(BatteryManager.EXTRA_LEVEL, 100)
            report(Power(plugged, level * 100 / intent.getIntExtra(BatteryManager.EXTRA_SCALE, 100).coerceAtLeast(1)))
        }
    }
    context.registerReceiver(receiver, IntentFilter(Intent.ACTION_BATTERY_CHANGED))  // Android keeps the last one ready
    try {
        awaitCancellation()
    } finally {
        context.unregisterReceiver(receiver)
    }
}
