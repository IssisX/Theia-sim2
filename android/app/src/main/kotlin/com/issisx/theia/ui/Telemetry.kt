package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Body
import com.issisx.theia.model.BodyKind
import com.issisx.theia.model.Telemetry

private class Stat(val label: String, val value: String, val color: Color = Ink.text)

/** One labeled number, as high as a control. */
@Composable
internal fun Reading(label: String, value: String, modifier: Modifier = Modifier, color: Color = Ink.text) {
    Column(modifier.heightIn(min = Cell), verticalArrangement = Arrangement.Center) {
        Txt(label, size = 10.sp, color = Ink.soft, maxLines = 1)
        Txt(value, size = 13.sp, color = color, weight = FontWeight.Medium, maxLines = 1)
    }
}

/** The two numbers that say whether the physics can be trusted. */
private fun drifts(t: Telemetry) = listOf("Energy drift" to t.energyDriftPct, "Spin drift" to t.angularMomentumDriftPct)
    .map { (label, value) -> Stat(label, formatDrift(value), if (driftIsBad(value)) Ink.red else Ink.text) }

@Composable
private fun Readings(items: List<Stat>, columns: Int, modifier: Modifier = Modifier) {
    ChoiceGrid(items, columnsForWords(columns), modifier) { stat, cell -> Reading(stat.label, stat.value, cell, stat.color) }
}

@Composable
internal fun Conservation(t: Telemetry) = Readings(drifts(t), 2)

/** What the run has come to, the moments worth going back to, and the bodies in it. */
@Composable
internal fun DataPage(screen: Screen, wide: Boolean) {
    val state = screen.state
    val t = state.telemetry
    val results = listOf(
        Stat("Disk, Moons", formatMass(t.diskMassLunar)),
        Stat("Moon seed", formatMass(t.moonSeedMassLunar), Ink.cyan),
        Stat("Disk iron", formatPercent(t.diskIronPct), Ink.cyan),
        Stat("Escaping", formatPercent(t.escapingPct), Ink.blue),
        Stat("Vapor", formatPercent(t.vaporPct)),
        Stat("Melt", formatPercent(t.meltPct)),
        Stat("Hottest", "${formatCount(t.peakTempK.toLong())} K"),
    )
    val engine = listOf(Stat("Frames/s", fixed(t.fps, 0)), Stat("Steps/s", fixed(t.stepsPerSecond, 0)))
    Readings(results + drifts(t) + engine, if (wide) 6 else 4)
    if (state.bookmarks.isNotEmpty()) {
        FitGrid(if (wide) 5 else 3, Modifier.fillMaxWidth()) {
            for (mark in state.bookmarks) {
                Chip("${mark.title} ${formatHours(mark.hours)}", false, { screen.actions.scrubTo(mark.hours) }, role = Role.Button)
            }
        }
    }
    BodyList(screen, wide)
    Button("Copy report", screen.actions::copyReport, kind = ButtonKind.QUIET)
}

private fun kindColor(kind: BodyKind): Color = when (kind) {
    BodyKind.EARTH -> Ink.text
    BodyKind.IMPACTOR -> Ink.soft
    BodyKind.CLUMP -> Ink.faint
    BodyKind.MOON_SEED -> Ink.cyan
    BodyKind.ESCAPING -> Ink.blue
}

private fun kindName(kind: BodyKind): String = when (kind) {
    BodyKind.EARTH -> "planet"
    BodyKind.IMPACTOR -> "impactor"
    BodyKind.CLUMP -> "clump"
    BodyKind.MOON_SEED -> "moon seed"
    BodyKind.ESCAPING -> "escaping"
}

/** Every body the analysis found. Tapping one makes the camera follow it and tells more; tapping again stops. */
@Composable
private fun BodyList(screen: Screen, wide: Boolean) {
    val bodies = screen.state.bodies
    val trackedId = screen.state.trackedId
    if (bodies.isEmpty()) return
    Heading("Bodies, in Moons", trailing = "Tap to follow")
    OpeningList(
        bodies, if (wide) 2 else 1, bodies.firstOrNull { it.id == trackedId },
        cell = { body, modifier ->
            val tracked = body.id == trackedId
            BodyRow(body, tracked, modifier) { screen.actions.track(if (tracked) 0 else body.id) }
        },
        more = { Readings(details(it), if (wide) 6 else 4, Modifier.padding(horizontal = 8.dp)) },
    )
}

@Composable
private fun BodyRow(body: Body, tracked: Boolean, modifier: Modifier, onClick: () -> Unit) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Row(
        modifier
            .height(Cell)
            .clip(Corner)
            .background(if (pressed) Ink.line else Ink.raised)
            .border(1.dp, if (tracked) Ink.amber else Color.Transparent, Corner)
            .semantics { selected = tracked }
            .press(interaction, onClick = onClick)
            .padding(horizontal = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Canvas(Modifier.size(8.dp)) { drawCircle(kindColor(body.kind)) }
        Txt(body.name, Modifier.weight(1f).padding(horizontal = 6.dp), size = 12.sp, weight = FontWeight.Medium, maxLines = 1)
        Txt(formatMass(body.massLunar), size = 13.sp, maxLines = 1)
    }
}

private fun details(body: Body): List<Stat> = buildList {
    add(Stat("Kind", kindName(body.kind)))
    add(Stat("Iron", formatPercent(body.ironPct), Ink.cyan))
    if (body.kind != BodyKind.EARTH) {
        val bound = body.semiMajorAxis > 0 && body.eccentricity < 1
        add(Stat("Distance", "${fixed(body.distance, 1)} R⊕"))
        add(Stat("Orbit size", if (bound) "${fixed(body.semiMajorAxis, 1)} R⊕" else "—"))
        add(Stat("Eccentricity", fixed(body.eccentricity, 2)))
        add(Stat("Period", formatPeriod(body.periodHours), if (body.periodHours.isInfinite()) Ink.blue else Ink.text))
    }
}
