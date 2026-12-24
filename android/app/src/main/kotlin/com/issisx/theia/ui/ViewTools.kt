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
import androidx.compose.foundation.layout.widthIn
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.CameraSnap
import com.issisx.theia.model.Overlay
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

internal val CameraSnap.title: String
    get() = name.lowercase().replaceFirstChar { it.uppercase() }

/** Everything about the picture, on one page without scrolling. */
@Composable
internal fun LookPage(screen: Screen) {
    val state = screen.state
    val actions = screen.actions
    Row(horizontalArrangement = Arrangement.spacedBy(Gap)) {
        Fuzziness(state.softness, actions::setSoftness, Modifier.weight(1f))
        Chip("Liquid skin", state.liquidSkin, { actions.setLiquidSkin(!state.liquidSkin) }, Modifier.width(72.dp.forWords), role = Role.Checkbox)
        Chip("Cut open", state.cutOpen, { actions.setCutOpen(!state.cutOpen) }, Modifier.width(66.dp.forWords), role = Role.Checkbox)
    }
    Choices("Color") {
        for (mode in ViewMode.values()) Chip(mode.title, mode == state.viewMode, { actions.setViewMode(mode) })
    }
    Choices("Show") {
        for (overlay in Overlay.values()) {
            val on = overlay in state.overlays
            Chip(overlay.title, on, { actions.setOverlay(overlay, !on) }, role = Role.Checkbox)
        }
    }
    Choices("Camera") {
        for (snap in CameraSnap.values()) {
            Chip(snap.title, snap == state.camera, { actions.snapCamera(snap) }, role = Role.Button, inner = 2.dp)
        }
    }
}

/** Choices with their name in front, in as few rows as hold them. */
@Composable
private fun Choices(name: String, content: @Composable () -> Unit) {
    Row {
        Box(Modifier.width(44.dp.forWords).height(Cell), contentAlignment = Alignment.CenterStart) {
            Txt(name, size = 11.sp, color = Ink.soft, maxLines = 1)
        }
        FitGrid(8, Modifier.weight(1f), content = content)
    }
}

/** How the particles are drawn, from solid balls to a glowing fluid. Follows the finger. */
@Composable
private fun Fuzziness(softness: Float, onChange: (Float) -> Unit, modifier: Modifier) {
    val value = when (val percent = (softness * 100).roundToInt()) {
        0 -> "Hard balls"
        100 -> "Soft glow"
        else -> "$percent %"
    }
    ValueBar("Fuzziness", value, "Fuzziness", softness, onChange, modifier)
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
