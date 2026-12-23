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
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Body
import com.issisx.theia.model.BodyKind
import com.issisx.theia.model.SimActions
import com.issisx.theia.model.Telemetry

private class Stat(val label: String, val value: String, val color: Color = Ink.text)

/** One labeled number. */
@Composable
private fun Reading(label: String, value: String, modifier: Modifier = Modifier, color: Color = Ink.text, big: Boolean = false) {
    Column(modifier) {
        Txt(label, size = 11.sp, color = Ink.soft, maxLines = 2)
        Txt(value, size = if (big) 18.sp else 14.sp, color = color, weight = FontWeight.Medium, maxLines = 1)
    }
}

/** The two numbers that say whether the physics can be trusted. */
@Composable
internal fun Conservation(energyPct: Double, momentumPct: Double, modifier: Modifier = Modifier, sideBySide: Boolean = false) {
    val bad = driftIsBad(energyPct) || driftIsBad(momentumPct)
    Column(modifier.fillMaxWidth().panel().padding(8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        val energy: @Composable (Modifier) -> Unit = {
            Reading("Energy drift", formatDrift(energyPct), it, if (driftIsBad(energyPct)) Ink.red else Ink.text, big = true)
        }
        val momentum: @Composable (Modifier) -> Unit = {
            Reading(
                "Angular momentum drift", formatDrift(momentumPct), it,
                if (driftIsBad(momentumPct)) Ink.red else Ink.text, big = true,
            )
        }
        if (sideBySide) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                energy(Modifier.weight(1f))
                momentum(Modifier.weight(1.4f))
            }
        } else {
            energy(Modifier)
            momentum(Modifier)
        }
        if (bad) Txt("Above 1 %: treat this run with caution.", size = 11.sp, color = Ink.red)
    }
}

/** Shown when the phone slows the physics to stay cool. */
@Composable
internal fun WarmNote(thermalStatus: Int, duty: Double, modifier: Modifier = Modifier) {
    if (thermalStatus < 2 && duty >= 0.95) return
    Column(modifier.fillMaxWidth().panel().padding(8.dp)) {
        Txt("The phone is warm, so physics runs slower.", size = 12.sp, color = Ink.soft)
        if (duty < 0.95) Txt("Using ${formatPercent(duty * 100)} of full speed", size = 11.sp, color = Ink.soft)
    }
}

@Composable
internal fun Stats(t: Telemetry, columns: Int, modifier: Modifier = Modifier) {
    val items = listOf(
        Stat("Time", formatHours(t.hours)),
        Stat("Disk, Moon masses", formatMass(t.diskMassLunar)),
        Stat("Escaping", formatPercent(t.escapingPct), Ink.blue),
        Stat("Peak temperature", "${formatCount(t.peakTempK.toLong())} K"),
        Stat("Vapor", formatPercent(t.vaporPct)),
        Stat("Melt", formatPercent(t.meltPct)),
        Stat("Moon seed, Moon masses", formatMass(t.moonSeedMassLunar), Ink.cyan),
        Stat("Disk iron", formatPercent(t.diskIronPct), Ink.cyan),
        Stat("Frames per second", fixed(t.fps, 0)),
        Stat("Particles", if (t.particles > 0) formatCount(t.particles.toLong()) else "—"),
        Stat("Physics steps per second", fixed(t.stepsPerSecond, 0)),
    )
    if (columns == 1) {
        // A narrow rail reads best as a table: name on the left, number on the right.
        Column(modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(5.dp)) {
            for (stat in items) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Txt(stat.label, Modifier.weight(1f).padding(end = 6.dp), size = 11.sp, color = Ink.soft)
                    Txt(stat.value, size = 13.sp, color = stat.color, weight = FontWeight.Medium, maxLines = 1)
                }
            }
        }
    } else {
        ChoiceGrid(items, columns, modifier, gap = 8.dp) { stat, cell ->
            Reading(stat.label, stat.value, cell, stat.color)
        }
    }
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

/** Every body the analysis found. Tapping one makes the camera follow it; tapping again stops. */
@Composable
internal fun BodyList(bodies: List<Body>, trackedId: Int, actions: SimActions, modifier: Modifier = Modifier, columns: Int = 3) {
    Column(modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Heading("Bodies", trailing = if (bodies.isEmpty()) null else "Tap to follow")
        if (bodies.isEmpty()) Txt("No bodies to list yet.", size = 12.sp, color = Ink.soft)
        for (body in bodies) {
            BodyRow(body, body.id == trackedId, columns) { actions.track(if (body.id == trackedId) 0 else body.id) }
        }
    }
}

@Composable
private fun BodyRow(body: Body, tracked: Boolean, columns: Int, onClick: () -> Unit) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Column(
        Modifier
            .fillMaxWidth()
            .clip(Corner)
            .background(if (pressed || tracked) Ink.raised else Ink.panel)
            .border(1.dp, if (tracked) Ink.amber else Ink.line, Corner)
            .semantics { selected = tracked }
            .press(interaction, onClick = onClick)
            .padding(8.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Canvas(Modifier.size(8.dp)) { drawCircle(kindColor(body.kind)) }
            Txt(body.name, Modifier.weight(1f).padding(start = 6.dp, end = 6.dp), weight = FontWeight.SemiBold, maxLines = 1)
            Txt(
                if (tracked) "following" else kindName(body.kind),
                size = 11.sp, color = if (tracked) Ink.amber else kindColor(body.kind).takeIf { it != Ink.faint } ?: Ink.soft,
                maxLines = 1,
            )
        }
        val items = buildList {
            add(Stat("Mass, Moons", formatMass(body.massLunar)))
            if (body.kind != BodyKind.EARTH) {
                add(Stat("Distance", "${fixed(body.distance, 1)} R⊕"))
                add(
                    Stat(
                        "Semi-major axis",
                        if (body.semiMajorAxis > 0 && body.eccentricity < 1) "${fixed(body.semiMajorAxis, 1)} R⊕" else "—",
                    ),
                )
                add(Stat("Eccentricity", fixed(body.eccentricity, 2)))
                add(Stat("Period", formatPeriod(body.periodHours), if (body.periodHours.isInfinite()) Ink.blue else Ink.text))
            }
            add(Stat("Iron", formatPercent(body.ironPct), Ink.cyan))
        }
        ChoiceGrid(items, columns) { stat, cell -> Reading(stat.label, stat.value, cell, stat.color) }
    }
}
