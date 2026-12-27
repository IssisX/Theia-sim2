package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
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

/** Everything about the picture: from where, in which colors, and how it is drawn. */
@Composable
internal fun LookPage(screen: Screen) {
    val state = screen.state
    Big(screen, "Camera", state.camera?.title ?: "By hand", Second, Ink.amber) { Cameras(screen, if (screen.low) 4 else 2, it) }
    Big(screen, "Color", state.viewMode.title, Third) { Colors(screen, it) }
    Fuzziness(screen)
    Effects(screen)
    Extras(screen)
}

@Composable
private fun Cameras(screen: Screen, columns: Int, modifier: Modifier) = Segments(columns, modifier.padding(top = 4.dp)) {
    for (snap in CameraSnap.values()) {
        Segment(snap.title, snap == screen.state.camera, { screen.actions.snapCamera(snap) }, role = Role.Button)
    }
}

@Composable
private fun Colors(screen: Screen, modifier: Modifier) = Segments(2, modifier.padding(top = 4.dp)) {
    for (mode in ViewMode.values()) Segment(mode.title, mode == screen.state.viewMode, { screen.actions.setViewMode(mode) })
}

private class Switch(val title: String, val on: Boolean, val set: (Boolean) -> Unit)

/** What an impact shows and does besides moving matter, each with a switch of its own. */
@Composable
private fun Effects(screen: Screen) {
    val state = screen.state
    val actions = screen.actions
    val switches = listOf(
        Switch(Overlay.SHOCKS.title, Overlay.SHOCKS in state.overlays) { actions.setOverlay(Overlay.SHOCKS, it) },
        Switch("Shock inside", state.shockInside, actions::setShockInside),
        Switch("Sound", state.sound, actions::setSound),
        Switch("Vibration", state.haptics, actions::setHaptics),
    )
    val count = switches.count { it.on }
    val summary = if (count == switches.size) "all on" else if (count == 0) "off" else "$count of ${switches.size}"
    val line = Opening(Item.EFFECTS, "Effects", summary) {
        FitGrid(if (screen.low) 3 else 2, Modifier.fillMaxWidth(), gap = 0.dp) {
            for (switch in switches) Tick(switch.title, switch.on, { switch.set(!switch.on) })
        }
    }
    Lines(screen, listOf(line))
}

/** How particles are drawn, and what is drawn besides them. */
@Composable
private fun Extras(screen: Screen) = FitGrid(if (screen.low) 3 else 2, Modifier.fillMaxWidth(), gap = 0.dp) {
    val state = screen.state
    Tick("Liquid skin", state.liquidSkin, { screen.actions.setLiquidSkin(!state.liquidSkin) })
    Tick("Cut open", state.cutOpen, { screen.actions.setCutOpen(!state.cutOpen) })
    for (overlay in Overlay.values()) {
        if (overlay == Overlay.SHOCKS) continue  // is with the other effects
        val on = overlay in state.overlays
        Tick(overlay.title, on, { screen.actions.setOverlay(overlay, !on) })
    }
}

internal fun softnessText(softness: Float) = when (val percent = (softness * 100).roundToInt()) {
    0 -> "Hard balls"
    100 -> "Soft glow"
    else -> "$percent %"
}

/** How the particles are drawn, from solid balls to a glowing fluid. Follows the finger. */
@Composable
private fun Fuzziness(screen: Screen) {
    val softness = screen.state.softness
    Column {
        Line("Fuzziness", softnessText(softness))
        ValueBar("Fuzziness", softnessText(softness), "Fuzziness", softness, screen.actions::setSoftness, Modifier.fillMaxWidth(), height = 26.dp, bare = true)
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
                    Canvas(Modifier.weight(1f, fill = false).size(72.dp, 4.dp)) {
                        if (band.colors.size > 1) drawRect(Brush.horizontalGradient(band.colors))
                        else band.colors.firstOrNull()?.let { drawRect(it) }
                    }
                    Txt(band.labels.last(), size = 11.sp, maxLines = 1, shadow = true)
                }
            }
        }
    }
}
