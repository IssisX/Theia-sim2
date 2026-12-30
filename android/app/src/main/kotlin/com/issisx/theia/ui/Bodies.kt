package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.BodyKind
import com.issisx.theia.model.BodyType
import com.issisx.theia.model.MOST_BODIES
import com.issisx.theia.model.MOST_HOLES
import com.issisx.theia.model.PlacedBody
import com.issisx.theia.model.SUN_IN_EARTHS
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.Way
import com.issisx.theia.model.bodyName

/** The sandbox: every body of the scene, and for the one that is chosen, here or on the picture, how heavy it is and what it does. */
@Composable
internal fun Bodies(screen: Screen) {
    val state = screen.state
    val bodies = state.params.bodies
    Column(verticalArrangement = Arrangement.spacedBy(5.dp)) {
        Title("Change it", Modifier.padding(top = if (screen.low) 0.dp else 4.dp))
        Txt("Drag a body, or its arrow to throw it.", size = 11.sp, color = Ink.soft, shadow = true)
        FitGrid(3, Modifier.fillMaxWidth()) {
            for (type in listOf(BodyType.PLANET, BodyType.STAR, BodyType.HOLE)) {
                val room = bodies.size < MOST_BODIES && (type != BodyType.HOLE || bodies.count { it.type == type } < MOST_HOLES)
                Button(
                    type.word, { screen.actions.addBody(type) }, Modifier.semantics { contentDescription = "Add a ${type.word.lowercase()}" },
                    ButtonKind.QUIET, enabled = room, icon = Glyph.PLUS,
                )
            }
        }
        OpeningList(
            bodies.indices.toList(), if (screen.low) 2 else 1, state.chosen.takeIf { it in bodies.indices },
            cell = { i ->
                val way = state.parts.getOrNull(i)?.takeIf { it.host >= 0 }?.way
                Choice(partName(state, i), weightText(bodies[i]), i == state.chosen, Modifier, { screen.actions.choose(if (i == state.chosen) -1 else i) }) {
                    BodyPicture(bodies[i].type, way)
                }
            },
            more = { i -> InSight(Modifier.padding(top = 2.dp, bottom = 6.dp)) { Chosen(screen, i) } },
        )
    }
}

@Composable
private fun Chosen(screen: Screen, i: Int) {
    val state = screen.state
    val bodies = state.params.bodies
    val body = bodies[i]
    val part = state.parts.getOrNull(i)
    val name = partName(state, i)
    val host = part?.host?.takeIf { it in bodies.indices }
    Column(verticalArrangement = Arrangement.spacedBy(3.dp)) {
        Parameter(massSetting(body, state.params.stars, name, screen.actions::setBodyMass), Modifier.fillMaxWidth())
        if (host == null) {
            Txt("The heaviest: the others go by it.", size = 11.sp, color = Ink.soft, maxLines = 1, shadow = true)
        } else {
            Txt("How it meets ${partName(state, host)}", size = 11.sp, color = Ink.soft, maxLines = 1, shadow = true)
            Segments(if (screen.low) 4 else 2, Modifier.fillMaxWidth()) {
                for (way in Way.entries) if (way != Way.BY_HAND) Segment(way.words, way == part.way, { screen.actions.setBodyWay(way) })
            }
        }
        // Without anything made of particles there is nothing to see.
        val rest = bodies.filterIndexed { k, other -> k != i && other.type != BodyType.HOLE }
        Button("Remove $name", screen.actions::removeBody, Modifier.fillMaxWidth(), ButtonKind.QUIET, enabled = rest.isNotEmpty(), height = 30.dp)
    }
}

/** Its mass, in the unit and on the scale that fit it. */
private fun massSetting(body: PlacedBody, stars: Boolean, name: String, set: (Float) -> Unit): Setting {
    val light = body.type == BodyType.HOLE && !stars  // counts in Earths here
    val scale = when (body.type) {
        BodyType.PLANET -> PLANET_SCALE
        BodyType.STAR -> STAR_SCALE
        BodyType.HOLE -> if (light) LIGHT_HOLE_SCALE else HOLE_SCALE
        BodyType.GALAXY -> GALAXY_SCALE
    }
    val unit = if (light) SUN_IN_EARTHS else 1.0
    return Setting(null, "Mass", weightText(body), "Mass of $name", scale, scale.powerOf(body.mass * unit)) {
        set((massAt(it).toFloat().coerceIn(scale.masses) / unit).toFloat())
    }
}

/** What the picture calls a body of the scene, "Star 2". */
internal fun partName(state: SimUiState, i: Int): String {
    val kind = when (state.params.bodies[i].type) {
        BodyType.PLANET -> BodyKind.PLANET
        BodyType.STAR -> BodyKind.STAR
        BodyType.HOLE -> BodyKind.HOLE
        BodyType.GALAXY -> BodyKind.GALAXY
    }
    val name = bodyName(kind, state.parts.getOrNull(i)?.ordinal ?: 0)
    if (kind == BodyKind.GALAXY) return name.split(' ').joinToString(" ") { word -> word.lowercase().replaceFirstChar { it.uppercase() } }
    return name.lowercase().replaceFirstChar { it.uppercase() }
}

private val BodyType.word: String
    get() = when (this) {
        BodyType.PLANET -> "Planet"
        BodyType.STAR -> "Star"
        BodyType.HOLE -> "Black hole"
        BodyType.GALAXY -> "Galaxy"
    }

private val Way.words: String
    get() = when (this) {
        Way.BY_HAND -> "Thrown"
        Way.FALLS -> "Falls in"
        Way.CIRCLES -> "Circles"
        Way.PASSES -> "Flies past"
        Way.RESTS -> "Let go"
    }

/** A body with the way that it takes about the one it goes by, or none at all. */
@Composable
private fun BodyPicture(type: BodyType, way: Way?) = Canvas(Modifier.size(30.dp, 26.dp)) {
    val r = size.height * if (way == null) 0.32f else 0.21f
    val at = if (way == null) center else Offset(size.width * 0.66f, size.height * 0.36f)
    val host = Offset(size.width * 0.26f, size.height * 0.72f)
    val line = 1.4.dp.toPx()
    when (way) {
        null -> {}
        Way.CIRCLES -> {
            val far = (at - host).getDistance()
            drawArc(Ink.amber, -130f, 160f, false, host - Offset(far, far), Size(2 * far, 2 * far), style = Stroke(line, cap = StrokeCap.Round))
        }
        Way.PASSES -> drawLine(Ink.amber, at + Offset(size.width * 0.26f, -size.height * 0.3f), at + Offset(-size.width * 0.52f, size.height * 0.02f), line, StrokeCap.Round)
        Way.FALLS, Way.BY_HAND -> drawLine(Ink.amber, at, host, line, StrokeCap.Round)
        Way.RESTS -> drawLine(Ink.amber, at, host, line, StrokeCap.Round, PathEffect.dashPathEffect(floatArrayOf(2.dp.toPx(), 3.dp.toPx())))
    }
    if (way != null) drawCircle(Ink.soft, 1.8.dp.toPx(), host)
    body(type, at, r)
}
