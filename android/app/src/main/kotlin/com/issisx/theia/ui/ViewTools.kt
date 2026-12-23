package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.CameraSnap
import com.issisx.theia.model.Overlay
import com.issisx.theia.model.SimActions
import com.issisx.theia.model.ViewMode
import kotlin.math.roundToInt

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
    FitGrid(4, modifier.fillMaxWidth()) {
        for (m in ViewMode.values()) Chip(m.title, m == mode, { actions.setViewMode(m) })
    }
}

@Composable
internal fun CameraChip(snap: CameraSnap, selected: Boolean, actions: SimActions, modifier: Modifier = Modifier) {
    Chip(snap.name, selected, { actions.snapCamera(snap) }, modifier, mono = true, size = 11.sp, role = Role.Button, inner = 1.dp)
}

@Composable
internal fun OverlayToggles(overlays: Set<Overlay>, actions: SimActions, columns: Int, modifier: Modifier = Modifier) {
    FitGrid(columns, modifier.fillMaxWidth()) {
        for (overlay in Overlay.values()) {
            val on = overlay in overlays
            Chip(overlay.title, on, { actions.setOverlay(overlay, !on) }, role = Role.Checkbox)
        }
    }
}

/** How the particles are drawn, from solid balls to a glowing fluid. Follows the finger. */
@Composable
internal fun Fuzziness(softness: Float, onChange: (Float) -> Unit) {
    Column {
        Txt("Fuzziness", size = 13.sp, weight = FontWeight.Medium)
        Slider(softness, "Fuzziness", "${(softness * 100).roundToInt()} %", onChange, Modifier.fillMaxWidth())
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Txt("Hard balls", size = 11.sp, color = Ink.soft)
            Txt("Soft glow", size = 11.sp, color = Ink.soft)
        }
    }
}

/** What the colors of the current view mean, in slim lines straight on the picture. */
@Composable
internal fun Legend(bands: List<LegendBand>, modifier: Modifier = Modifier) {
    Column(modifier, verticalArrangement = Arrangement.spacedBy(2.dp)) {
        for (band in bands) {
            if (isCategorical(band.colors.size, band.labels)) {
                for (i in band.colors.indices) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Canvas(Modifier.size(8.dp)) { drawRect(band.colors[i]) }
                        Txt(band.labels[i], Modifier.padding(start = 6.dp), size = 11.sp, maxLines = 1, shadow = true)
                    }
                }
            } else if (band.labels.isNotEmpty()) {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    // "Rock temperature" is "Rock" here: the unit says the rest.
                    if (bands.size > 1) Txt(band.title.substringBefore(' '), Modifier.widthIn(min = 26.dp), size = 11.sp, color = Ink.soft, maxLines = 1, shadow = true)
                    Txt(band.labels.first(), size = 11.sp, maxLines = 1, shadow = true)
                    Canvas(Modifier.size(72.dp, 4.dp)) {
                        if (band.colors.size > 1) drawRect(Brush.horizontalGradient(band.colors))
                        else band.colors.firstOrNull()?.let { drawRect(it) }
                    }
                    Txt(band.labels.last(), size = 11.sp, maxLines = 1, shadow = true)
                }
            }
        }
    }
}
