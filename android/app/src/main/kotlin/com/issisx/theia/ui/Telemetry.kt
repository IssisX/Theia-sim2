package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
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
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.AlbumState
import com.issisx.theia.model.Body
import com.issisx.theia.model.BodyKind
import com.issisx.theia.model.BodyType
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.Telemetry

internal class Stat(val label: String, val value: String, val color: Color = Ink.text)

/** The two numbers that say whether the physics can be trusted. */
private fun drifts(t: Telemetry) = listOf("Energy drift" to t.energyDriftPct, "Spin drift" to t.angularMomentumDriftPct)
    .map { (label, value) -> Stat(label, formatDrift(value), if (driftIsBad(value)) Ink.red else Ink.text) }

/** What the run has come to: the Moon that may be, what is in orbit and what is lost, then everything else. */
@Composable
internal fun DataPage(screen: Screen) {
    val t = screen.state.telemetry
    val params = screen.state.params
    val all = results(screen.state)
    val first = all.first()
    Big(screen, if (params.small || params.scene) first.label else "Moon seed, in Moons", first.value, First, first.color)
    if (screen.low) {
        Row {
            for (stat in all.drop(1)) Box(Modifier.weight(1f)) { Big(screen, stat.label, stat.value, Third, stat.color) }
        }
    } else {
        for (stat in all.drop(1)) Big(screen, stat.label, stat.value, Third, stat.color)
    }
    if (screen.state.bodies.isNotEmpty()) BodyList(screen)
    if (screen.state.bookmarks.isNotEmpty()) HitList(screen)
    Column {
        Heading(if (params.galaxies) "Stars" else if (params.stars) "Gas" else "Rock")
        Facts(screen, matter(t, params))
    }
    Column {
        Heading("Checks")
        Facts(screen, drifts(t) + listOf(Stat("Frames/s", fixed(t.fps, 0)), Stat("Steps/s", fixed(t.stepsPerSecond, 0))))
    }
    Button("Copy report", screen.actions::copyReport, Modifier.fillMaxWidth())
    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
        val album = screen.state.album
        Tick("Let Claude see this app", album.on, { screen.actions.setAlbum(!album.on) })
        Txt(albumText(album), size = 11.sp, color = if (album.lost) Ink.red else Ink.soft, shadow = true)
    }
}

internal fun albumText(album: AlbumState) = when {
    album.lost -> "The file cannot be written. Switch this off and on again to pick a new place."
    !album.on -> "Keeps the report and pictures of the screen in one file. You pick its place once, like your Google Drive."
    album.saved == null -> "Saves the first pictures in a moment."
    else -> "Last saved at ${album.saved}."
}

/** The numbers a run is about: in Moon masses and in percent of everything, or where all matter of a scene is. */
internal fun results(state: SimUiState): List<Stat> {
    val (t, p) = state.telemetry to state.params
    if (p.galaxies) return galaxyResults(t)
    if (p.scene) {
        val holes = p.bodies.any { it.type == BodyType.HOLE }
        val loose = (100 - t.wholePct - t.swallowedPct - t.escapingPct).coerceAtLeast(0.0)
        return listOfNotNull(
            Stat(if (holes) "Still whole" else if (p.stars) "In stars" else "In planets", formatPercent(t.wholePct), Ink.cyan),
            Stat(if (holes) "Circling" else if (p.stars) "Loose gas" else "Loose rock", formatPercent(loose)),
            Stat("Flying off", formatPercent(t.escapingPct), Ink.blue),
            if (holes) Stat("Swallowed", formatPercent(t.swallowedPct)) else null,
        )
    }
    return listOf(
        Stat("Moon seed", massText(t.moonSeedMassLunar, p), Ink.cyan),
        Stat(if (p.small) "Disk" else "Disk, in Moons", massText(t.diskMassLunar, p)),
        Stat("Escaping", formatPercent(t.escapingPct), Ink.blue),
    )
}

private fun matter(t: Telemetry, p: ImpactParams) = if (p.galaxies) galaxyFacts(t) else listOfNotNull(
    Stat("Hottest", temperatureText(t.peakTempK)),
    if (p.scene) Stat("Fastest", speedText(t.maxSpeedKms.toFloat())) else null,
    if (p.stars) null else Stat("Vapor", formatPercent(t.vaporPct)),
    if (p.stars) null else Stat("Melt", formatPercent(t.meltPct)),
    if (p.scene) null else Stat("Disk iron", formatPercent(t.diskIronPct)),
)

private fun kindColor(kind: BodyKind): Color = when (kind) {
    BodyKind.EARTH, BodyKind.PLANET -> Ink.text
    BodyKind.IMPACTOR -> Ink.soft
    BodyKind.CLUMP -> Ink.faint
    BodyKind.MOON_SEED -> Ink.cyan
    BodyKind.ESCAPING -> Ink.blue
    BodyKind.STAR, BodyKind.HOLE, BodyKind.GALAXY -> Ink.amber
}

private fun kindName(kind: BodyKind): String = when (kind) {
    BodyKind.EARTH, BodyKind.PLANET -> "planet"
    BodyKind.IMPACTOR -> "impactor"
    BodyKind.CLUMP -> "clump"
    BodyKind.MOON_SEED -> "moon seed"
    BodyKind.ESCAPING -> "escaping"
    BodyKind.STAR -> "star"
    BodyKind.HOLE -> "black hole"
    BodyKind.GALAXY -> "galaxy"
}

/** Every body the analysis found. Tapping one makes the camera follow it and tells more; tapping again stops. */
@Composable
private fun BodyList(screen: Screen) {
    val bodies = screen.state.bodies
    val trackedId = screen.state.trackedId
    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Heading(screen.state.params.run { if (galaxies) "Bodies, in Suns" else if (small || scene) "Bodies" else "Bodies, in Moons" }, trailing = "Tap to follow")
        OpeningList(
            bodies, 1, bodies.firstOrNull { it.id == trackedId },
            cell = { body ->
                val tracked = body.id == trackedId
                BodyRow(body, bodyMassText(body.massLunar, body.kind, screen.state.params), tracked) { screen.actions.track(if (tracked) 0 else body.id) }
            },
            more = { Box(Modifier.padding(start = 14.dp, bottom = 4.dp)) { Facts(screen, details(it, screen.state.params, it === bodies.first())) } },
        )
    }
}

/** Every hit of the recording. The time line only names those it has room for. */
@Composable
private fun HitList(screen: Screen) {
    Column(verticalArrangement = Arrangement.spacedBy(3.dp)) {
        val params = screen.state.params
        Heading(if (params.galaxies) "Events" else if (params.scene) "Events, in hours" else "Hits, in hours", trailing = "Tap to see one")
        for (mark in screen.state.bookmarks) {
            Line(mark.titleIn(params), if (params.galaxies) clockWithUnit(mark.hours, params) else formatHours(mark.hours), opens = false) { screen.actions.scrubTo(mark.hours) }
        }
    }
}

@Composable
private fun BodyRow(body: Body, mass: String, tracked: Boolean, onClick: () -> Unit) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Row(
        Modifier
            .heightIn(min = LineHeight)
            .clip(Corner)
            .background(if (tracked) Ink.picked else Ink.field(pressed))
            .semantics { selected = tracked }
            .press(interaction, onClick = onClick)
            .padding(horizontal = 8.dp, vertical = 3.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Canvas(Modifier.size(8.dp)) { drawCircle(kindColor(body.kind)) }
        Txt(body.name, Modifier.weight(1f).padding(horizontal = 6.dp), color = if (tracked) Ink.amber else Ink.text, shadow = true)
        Txt(mass, size = 13.sp, color = if (tracked) Ink.amber else Ink.text, weight = FontWeight.Medium, maxLines = 1, shadow = true)
    }
}

private fun details(body: Body, params: ImpactParams, first: Boolean): List<Stat> = buildList {
    add(Stat("Kind", kindName(body.kind)))
    if (body.kind == BodyKind.STAR) add(Stat("Mean heat", temperatureText(body.meanTempK)))
    else if (body.kind != BodyKind.HOLE && params.rocky) add(Stat("Iron", formatPercent(body.ironPct), Ink.cyan))
    // All others count from the heaviest.
    if (body.kind != BodyKind.EARTH && !(params.scene && first)) {
        val bound = body.semiMajorAxis > 0 && body.eccentricity < 1
        add(Stat("Distance", distanceText(body.distance, params)))
        // What pulls at a galaxy is all around it, not in one point: its orbit has no numbers.
        if (params.galaxies) return@buildList
        add(Stat("Orbit size", if (bound) distanceText(body.semiMajorAxis, params) else "—"))
        add(Stat("Eccentricity", fixed(body.eccentricity, 2)))
        add(Stat("Period", formatPeriod(body.periodHours), if (body.periodHours.isInfinite()) Ink.blue else Ink.text))
    }
}
