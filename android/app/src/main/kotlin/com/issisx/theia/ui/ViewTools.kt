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
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.BodyType
import com.issisx.theia.model.CameraSnap
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.Overlay
import com.issisx.theia.model.ViewMode
import kotlin.math.roundToInt

private fun ViewMode.titleIn(p: ImpactParams): String = when (this) {
    ViewMode.THERMAL -> if (p.galaxies) "Starlight" else "Thermal"
    ViewMode.VELOCITY -> "Velocity"
    ViewMode.MATERIAL -> "Material"
    ViewMode.PHASE -> "Phase"
}

/** Among galaxies the ground is Earth's, at night. */
internal fun CameraSnap.titleIn(p: ImpactParams): String = if (this == CameraSnap.GROUND && p.galaxies) "Night sky" else title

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
    Group("Camera") { Cameras(screen, if (screen.low) 5 else 3, Modifier) }
    Group("Color") { Colors(screen, Modifier) }
    Group("Surface") {
        // All but the last two are about rock.
        val stars = state.params.stars
        if (!stars) Fuzziness(screen)
        // Every star of a galaxy is a point of its own, with nothing inside, and never coarser than that.
        if (state.params.galaxies) return@Group
        Ticks(screen) {
            if (!stars) Tick("Real planets", state.realPlanets, { screen.actions.setRealPlanets(!state.realPlanets) })
            if (!stars) Tick("Sunlight", state.sunlight, { screen.actions.setSunlight(!state.sunlight) })
            if (!stars) Tick("Liquid skin", state.liquidSkin, { screen.actions.setLiquidSkin(!state.liquidSkin) })
            Tick("Cut open", state.cutOpen, { screen.actions.setCutOpen(!state.cutOpen) })
            Tick("Full sharpness", state.fullSharpness, { screen.actions.setFullSharpness(!state.fullSharpness) })
        }
        Txt("Full sharpness: heavy moments may turn choppy", size = 11.sp, color = Ink.soft, shadow = true)
    }
    if (!state.params.galaxies) Group("When it hits") { Effects(screen) }  // that takes millions of years
    Group("Drawn on top") { Extras(screen) }
}

/** What belongs together, under a name that stands out. */
@Composable
private fun Group(name: String, content: @Composable () -> Unit) = Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
    Title(name)
    content()
}

@Composable
private fun Cameras(screen: Screen, columns: Int, modifier: Modifier) = Segments(columns, modifier.fillMaxWidth()) {
    for (snap in CameraSnap.values()) {
        val params = screen.state.params
        if (snap == CameraSnap.GROUND && params.scene && !params.galaxies) continue  // nobody could stand there for long
        Segment(snap.titleIn(params), snap == screen.state.camera, { screen.actions.snapCamera(snap) }, role = Role.Button)
    }
}

/** The gas of a star is neither solid nor liquid nor vapor: there the picture shows its heat instead. Nor has a galaxy any rock. */
@Composable
private fun Colors(screen: Screen, modifier: Modifier) {
    val params = screen.state.params
    val shown = screen.state.viewMode.let { if (!params.rocky && it == ViewMode.PHASE) ViewMode.THERMAL else it }
    val modes = ViewMode.entries.filter { it != ViewMode.PHASE || params.rocky }
    Segments(if (screen.low || !params.rocky) modes.size else 2, modifier.fillMaxWidth()) {
        for (mode in modes) Segment(mode.titleIn(params), mode == shown, { screen.actions.setViewMode(mode) })
    }
}

@Composable
private fun Ticks(screen: Screen, content: @Composable () -> Unit) =
    FitGrid(if (screen.low) 3 else 2, Modifier.fillMaxWidth(), gap = 2.dp, content = content)

/** What an impact shows and does besides moving matter. */
@Composable
private fun Effects(screen: Screen) {
    val state = screen.state
    val actions = screen.actions
    val stars = state.params.stars
    Ticks(screen) {
        if (!stars) Tick(Overlay.SHOCKS.title, Overlay.SHOCKS in state.overlays, { actions.setOverlay(Overlay.SHOCKS, Overlay.SHOCKS !in state.overlays) })
        if (!stars) Tick("Shock inside", state.shockInside, { actions.setShockInside(!state.shockInside) })
        if (!stars) Tick("Debris rain", state.debrisRain, { actions.setDebrisRain(!state.debrisRain) })
        if (!stars) Tick("Vapor cloud", state.vaporCloud, { actions.setVaporCloud(!state.vaporCloud) })
        if (!stars && !state.params.small) Tick("Magma ocean", state.magmaOcean, { actions.setMagmaOcean(!state.magmaOcean) })
        // It is part of how a run is calculated, but this is where one looks for sharper shocks.
        if (state.lab.running == null && !state.params.small && !stars) Tick("Shock engine", state.params.shockEngine, { actions.setShockEngine(!state.params.shockEngine) })
        Tick("Sound", state.sound, { actions.setSound(!state.sound) })
        Tick("Vibration", state.haptics, { actions.setHaptics(!state.haptics) })
    }
    if (!stars) Txt(
        if (state.params.small) "Small worlds hit too slowly for shock waves" else "Shock engine: sharper shocks, a fifth slower",
        size = 11.sp, color = Ink.soft, shadow = true,
    )
    if (!stars && !state.params.small) Txt("Magma ocean: more Cooling grows a crust sooner", size = 11.sp, color = Ink.soft, shadow = true)
}

/** What is drawn besides the particles. */
@Composable
private fun Extras(screen: Screen) = Ticks(screen) {
    val state = screen.state
    for (overlay in Overlay.values()) {
        if (overlay == Overlay.SHOCKS) continue  // is with the other effects
        // A planet has one edge of what gets away. Among several bodies nobody could say from where, and only a hole tears.
        if (state.params.scene && (overlay == Overlay.ESCAPE || overlay == Overlay.ROCHE && state.params.bodies.none { it.type == BodyType.HOLE })) continue
        val on = overlay in state.overlays
        Tick(overlay.title, on, { screen.actions.setOverlay(overlay, !on) })
    }
}

internal fun softnessText(softness: Float) = when (val percent = (softness * 100).roundToInt()) {
    0 -> "Sharp"
    100 -> "Soft"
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
                // Many stand in two columns, or they would hide a good part of a small picture.
                val n = band.colors.size
                Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    for (column in band.colors.indices.chunked(if (n > 5) (n + 1) / 2 else n)) Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                        for (i in column) Row(verticalAlignment = Alignment.CenterVertically) {
                            Canvas(Modifier.size(8.dp)) { drawRect(band.colors[i]) }
                            Txt(band.labels[i], Modifier.padding(start = 6.dp), size = 11.sp, maxLines = 1, shadow = true)
                        }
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
