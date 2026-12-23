package com.issisx.theia.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.issisx.theia.model.CameraSnap
import com.issisx.theia.model.RunMode

/** Everything that is not in the strip. The tabs sit at the bottom, by the thumb, and stay put as contents change. */
@Composable
internal fun Menu(screen: Screen, modifier: Modifier = Modifier) {
    val memory = screen.memory
    Column(modifier.panel().blockTouches()) {
        Column(
            Modifier
                .weight(1f, fill = false)
                .verticalScroll(memory.scrolls[memory.tab.ordinal])
                .padding(horizontal = 8.dp, vertical = 6.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            when (memory.tab) {
                Tab.SETUP -> Setup(screen)
                Tab.LOOK -> Look(screen)
                Tab.DATA -> Data(screen)
                Tab.RUNS -> RunsPanel(screen)
            }
        }
        Hairline()
        Row(Modifier.fillMaxWidth().padding(4.dp), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            for (tab in Tab.values()) Chip(tab.title, tab == memory.tab, { memory.tab = tab }, Modifier.weight(1f))
        }
    }
}

/** Editable before launch, read-only once a run exists. */
@Composable
private fun Setup(screen: Screen) {
    ParticleControl(screen)
    if (screen.state.telemetry.mode == RunMode.STAGED) {
        SetupPanel(screen)
    } else {
        ConfirmButton("New setup", screen.actions::reset, Modifier.fillMaxWidth())
        LockedParams(screen.state.params, screen.state.preview, screen.state.telemetry.branchedAtHours)
    }
}

@Composable
private fun Look(screen: Screen) {
    val state = screen.state
    Fuzziness(state.softness, screen.actions::setSoftness)
    ViewTabs(state.viewMode, screen.actions)
    Heading("Show")
    OverlayToggles(state.overlays, screen.actions, 3)
    Heading("Camera")
    FitGrid(4, Modifier.fillMaxWidth()) {
        for (snap in CameraSnap.values()) CameraChip(snap, snap == state.camera, screen.actions)
    }
    Switch("Vibration", state.haptics, screen.actions::setHaptics)
}

@Composable
private fun Data(screen: Screen) {
    val state = screen.state
    val t = state.telemetry
    Conservation(t.energyDriftPct, t.angularMomentumDriftPct)
    Stats(t, 3)
    if (state.bookmarks.isNotEmpty()) {
        Heading("Events")
        FitGrid(3, Modifier.fillMaxWidth()) {
            for (mark in state.bookmarks) {
                Button("${mark.title} ${formatHours(mark.hours)}", { screen.actions.scrubTo(mark.hours) })
            }
        }
    }
    BodyList(state.bodies, state.trackedId, screen.actions)
}
