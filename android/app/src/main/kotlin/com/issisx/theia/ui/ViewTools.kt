package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.CameraSnap
import com.issisx.theia.model.Overlay
import com.issisx.theia.model.SimActions
import com.issisx.theia.model.ViewMode

internal val ViewMode.title: String
    get() = when (this) {
        ViewMode.THERMAL -> "Thermal"
        ViewMode.VELOCITY -> "Velocity"
        ViewMode.MATERIAL -> "Material"
        ViewMode.PHASE -> "Phase"
    }

internal val Overlay.title: String
    get() = when (this) {
        Overlay.GRID -> "Grid"
        Overlay.ROCHE -> "Roche limit"
        Overlay.ESCAPE -> "Escape speed"
        Overlay.LABELS -> "Labels"
        Overlay.TRAILS -> "Trails"
        Overlay.SHOCKS -> "Shock waves"
    }

@Composable
internal fun ViewTabs(mode: ViewMode, actions: SimActions, modifier: Modifier = Modifier) {
    Row(modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
        for (m in ViewMode.values()) {
            Chip(m.title, m == mode, { actions.setViewMode(m) }, Modifier.weight(1f))
        }
    }
}

@Composable
internal fun CameraChip(snap: CameraSnap, selected: Boolean, actions: SimActions, modifier: Modifier = Modifier) {
    Chip(snap.name, selected, { actions.snapCamera(snap) }, modifier, mono = true, size = 11.sp, role = Role.Button, inner = 1.dp)
}

/** The seven camera snaps in one row, for places with width to spare. */
@Composable
internal fun CameraRow(camera: CameraSnap?, actions: SimActions, modifier: Modifier = Modifier) {
    Row(modifier, horizontalArrangement = Arrangement.spacedBy(2.dp)) {
        for (snap in CameraSnap.values()) CameraChip(snap, snap == camera, actions, Modifier.weight(1f))
    }
}

@Composable
internal fun CameraColumn(camera: CameraSnap?, actions: SimActions, modifier: Modifier = Modifier, columns: Int = 1) {
    Box(modifier.width(56.dp * columns)) {
        ChoiceGrid(CameraSnap.values().toList(), columns, gap = 3.dp) { snap, cell ->
            CameraChip(snap, snap == camera, actions, cell)
        }
    }
}

@Composable
internal fun OverlayToggles(overlays: Set<Overlay>, actions: SimActions, columns: Int, modifier: Modifier = Modifier) {
    ChoiceGrid(Overlay.values().toList(), columns, modifier) { overlay, cell ->
        val on = overlay in overlays
        Chip(overlay.title, on, { actions.setOverlay(overlay, !on) }, cell, role = Role.Checkbox)
    }
}

/** What the colors of the current view mean. */
@Composable
internal fun Legend(bands: List<LegendBand>, modifier: Modifier = Modifier) {
    if (bands.isEmpty()) return
    Column(modifier.panel().padding(horizontal = 8.dp, vertical = 6.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        for (band in bands) {
            Column(verticalArrangement = Arrangement.spacedBy(3.dp)) {
                Txt(band.title, size = 11.sp, color = Ink.soft, maxLines = 1)
                if (isCategorical(band.colors.size, band.labels)) {
                    ChoiceGrid(band.colors.indices.toList(), 2) { i, cell ->
                        Row(cell, verticalAlignment = Alignment.CenterVertically) {
                            Canvas(Modifier.size(10.dp)) { drawRect(band.colors[i]) }
                            Txt(band.labels[i], Modifier.padding(start = 6.dp), size = 11.sp, maxLines = 1)
                        }
                    }
                } else {
                    Canvas(Modifier.fillMaxWidth().height(8.dp)) {
                        if (band.colors.size > 1) {
                            drawRect(Brush.horizontalGradient(band.colors))
                        } else if (band.colors.isNotEmpty()) {
                            drawRect(band.colors[0])
                        }
                    }
                    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                        for (label in band.labels) Box { Txt(label, size = 11.sp, maxLines = 1) }
                    }
                }
            }
        }
    }
}
