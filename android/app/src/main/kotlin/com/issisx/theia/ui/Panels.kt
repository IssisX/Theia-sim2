package com.issisx.theia.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.CameraSnap
import com.issisx.theia.model.RunMode

/** Panels shared by the three layouts. */

/** Editable before launch, read-only once a run exists. */
@Composable
internal fun Settings(screen: Screen, onSlingshot: (Boolean) -> Unit = {}) {
    val state = screen.state
    val t = state.telemetry
    if (t.mode == RunMode.STAGED) {
        SetupPanel(
            state.params, state.preview, state.aiming, state.aimTool, state.aimPlane,
            screen.actions, onSlingshot = onSlingshot,
        )
    } else {
        LockedParams(state.params, state.preview, t.branchedAtHours)
        Txt("Settings are fixed once a run has started.", size = 12.sp, color = Ink.soft)
        // While running or paused the same button sits in the transport.
        if (t.mode == RunMode.REPLAY) ConfirmButton("New setup", screen.actions::reset, Modifier.fillMaxWidth())
    }
}

@Composable
internal fun ViewPanel(screen: Screen, overlayColumns: Int, cameraColumns: Int = 0) {
    val state = screen.state
    Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Heading("Overlays")
        OverlayToggles(state.overlays, screen.actions, overlayColumns)
        if (cameraColumns > 0) {
            Heading("Camera")
            FitGrid(cameraColumns, Modifier.fillMaxWidth()) {
                for (snap in CameraSnap.values()) CameraChip(snap, snap == state.camera, screen.actions)
            }
        }
        Hairline()
        Switch("Haptics", state.haptics, screen.actions::setHaptics, note = "Vibrate on impacts and controls")
    }
}

@Composable
internal fun Runs(screen: Screen) {
    val state = screen.state
    RunsPanel(
        state.experiments, state.currentExperimentId, state.telemetry.mode == RunMode.PAUSED,
        screen.actions, screen.memory,
    )
}
