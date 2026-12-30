package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.drawscope.withTransform
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.semantics.ProgressBarRangeInfo
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.onClick
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.setProgress
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Bookmark
import com.issisx.theia.model.EventKind
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.SimUiState
import kotlin.math.abs
import kotlin.math.roundToInt

internal fun Bookmark.titleIn(p: ImpactParams): String = when (kind) {
    EventKind.PEAK_IMPACT -> "Impact"
    EventKind.RECOLLISION -> if (p.galaxies) "One galaxy" else "Re-impact"
    EventKind.FLYBY -> "Closest"
}

/** What the finger is doing on the timeline: the moment under it, or null, and how much its drag is slowed. */
internal class Scrub {
    var hours by mutableStateOf<Double?>(null)
    var factor by mutableFloatStateOf(1f)

    /** Where the event names stand along the trace, so that a finger can take hold of one and drag on. */
    var names = emptyList<Name>()

    class Name(val from: Float, val to: Float, val hours: Double)
}

/**
 * The recording as a bar that can be dragged: shock heating as a filled trace, events as ticks, and the
 * playhead. Moving the finger away from the bar slows the drag. The trace starts [traceTop] below the
 * upper edge and ends [bottom] above the lower one, so the touch area can be taller than the drawing.
 * [upright], it runs from top to bottom, with the trace rising to the right from [bottom] off the left edge.
 */
@Composable
internal fun TimelineBar(screen: Screen, scrub: Scrub, traceTop: Dp, bottom: Dp, modifier: Modifier = Modifier, upright: Boolean = false) {
    val state = screen.state
    val hours = state.telemetry.hours
    val endHours = state.telemetry.endHours
    val bookmarks = state.bookmarks
    val shockCurve = state.shockCurve
    val end by rememberUpdatedState(endHours)
    val marks by rememberUpdatedState(bookmarks)
    val scrubTo by rememberUpdatedState(screen.actions::scrubTo)
    DisposableEffect(scrub) {
        onDispose {
            scrub.hours = null
            scrub.factor = 1f
        }
    }
    Canvas(
        modifier
            .semantics {
                contentDescription = "Timeline"
                stateDescription = "${clockText(hours, state.params)} of ${clockWithUnit(endHours, state.params)}"
                val at = if (endHours > 0) (hours / endHours).toFloat().coerceIn(0f, 1f) else 0f
                progressBarRangeInfo = ProgressBarRangeInfo(at, 0f..1f)
                setProgress {
                    scrubTo(it.coerceIn(0f, 1f) * end)
                    true
                }
            }
            .pointerInput(scrub, upright) {
                fun along(at: Offset) = if (upright) at.y else at.x
                fun across(at: Offset) = if (upright) at.x else at.y
                awaitEachGesture {
                    val down = awaitFirstDown()
                    down.consume()
                    val length = (if (upright) size.height else size.width).toFloat()
                    val depth = if (upright) size.width else size.height
                    val start = along(down.position)
                    // Names stand beyond the trace: over it, or to the right of an upright one.
                    val atNames = if (upright) down.position.x > NamesFrom.toPx() else down.position.y < traceTop.toPx()
                    val ticks = marks.map { if (end > 0) (it.hours / end).toFloat() * length else 0f }
                    val name = scrub.names.firstOrNull { atNames && start in it.from..it.to }
                    val hit = nearestMark(start, ticks, 10.dp.toPx())
                    var target = name?.hours ?: if (hit >= 0) marks[hit].hours else hoursAt(start, length, end)
                    var last = start
                    var moved = false
                    scrub.hours = target
                    scrubTo(target)
                    while (true) {
                        val change = awaitPointerEvent().changes.firstOrNull { it.id == down.id } ?: break
                        if (!change.pressed) break
                        val side = across(change.position)
                        val away = if (side < 0) -side else (side - depth).coerceAtLeast(0f)
                        scrub.factor = scrubFactor(away / density)
                        // A touch that snapped to an event stays there until it really moves.
                        if (!moved && abs(along(change.position) - start) < viewConfiguration.touchSlop && scrub.factor == 1f) {
                            change.consume()
                            continue
                        }
                        moved = true
                        val next = scrubStep(target, along(change.position) - last, length, end, scrub.factor)
                        last = along(change.position)
                        change.consume()
                        if (next != target) {
                            target = next
                            scrub.hours = next
                            scrubTo(next)
                        }
                    }
                    scrub.hours = null
                    scrub.factor = 1f
                }
            },
    ) {
        val top = traceTop.toPx()
        val length = if (upright) size.height else size.width
        val base = (if (upright) NamesFrom.toPx() else size.height) - bottom.toPx()
        val turn = NamesFrom.toPx()
        withTransform({
            // Drawn lying down, then turned so that its upper side is on the right.
            if (upright) {
                translate(turn, 0f)
                rotate(90f, Offset.Zero)
            }
        }) {
            val trace = Path()
            trace.moveTo(0f, base)
            if (shockCurve.size > 1) {
                for (i in shockCurve.indices) {
                    val x = length * i / (shockCurve.size - 1)
                    trace.lineTo(x, base - (base - top) * shockCurve[i].coerceIn(0f, 1f))
                }
            }
            trace.lineTo(length, base)
            trace.close()
            // Read here, while drawing, so a moving playhead does not recompose anything.
            val at = screen.playhead().coerceIn(0f, 1f) * length
            drawPath(trace, Ink.edge)
            clipRect(0f, 0f, at, base) { drawPath(trace, Ink.faint) }
            drawPath(trace, Ink.soft, style = Stroke(1.dp.toPx()))
            drawLine(Ink.edge, Offset(0f, base), Offset(length, base), 2.dp.toPx())
            if (endHours > 0) {
                for (mark in bookmarks) {
                    val x = (mark.hours / endHours).toFloat().coerceIn(0f, 1f) * length
                    drawLine(Ink.text, Offset(x, top - 6.dp.toPx()), Offset(x, base), 1.dp.toPx())
                }
            }
            drawLine(Ink.amber, Offset(at, top - 6.dp.toPx()), Offset(at, base), 2.dp.toPx())
            drawCircle(Ink.amber, 6.dp.toPx(), Offset(at, base))
            drawCircle(Ink.black, 2.dp.toPx(), Offset(at, base))
        }
    }
}

/** How far an upright time line reaches from its left edge; the names of its events follow. */
private val NamesFrom = 44.dp

/** The time line standing on its end, each event named beside it at its height. */
@Composable
internal fun UprightTimeline(screen: Screen, scrub: Scrub, modifier: Modifier = Modifier) {
    Box(modifier.padding(vertical = 8.dp)) {
        TimelineBar(screen, scrub, traceTop = 6.dp, bottom = 9.dp, Modifier.fillMaxSize(), upright = true)
        BookmarkLabels(screen.state, scrub, screen.actions::scrubTo)
    }
}

/** Event names beside the trace, pushed apart so they never cover each other. The bar below takes their touches. */
@Composable
private fun BookmarkLabels(state: SimUiState, scrub: Scrub, onJump: (Double) -> Unit) {
    val (bookmarks, endHours) = state.bookmarks to state.telemetry.endHours
    Layout(
        content = { for (mark in bookmarks) BookmarkLabel(mark, state.params, held = scrub.hours == mark.hours) { onJump(mark.hours) } },
        modifier = Modifier.fillMaxSize(),
    ) { measurables, constraints ->
        val from = NamesFrom.roundToPx()
        val length = constraints.maxHeight.toFloat()
        val placeables = measurables.map { it.measure(Constraints(maxWidth = (constraints.maxWidth - from).coerceAtLeast(0))) }
        val gap = 2.dp.toPx()
        val heights = placeables.map { it.height.toFloat() }
        val chosen = fittingLabels(bookmarks.map { it.strength }, heights, length, gap)
            .sortedBy { bookmarks[it].hours }
        val centers = chosen.map {
            if (endHours > 0) (bookmarks[it].hours / endHours).toFloat().coerceIn(0f, 1f) * length else 0f
        }
        val tops = placeLabels(centers, chosen.map { heights[it] }, length, gap)
        scrub.names = chosen.mapIndexed { n, i -> Scrub.Name(tops[n], tops[n] + heights[i], bookmarks[i].hours) }
        layout(constraints.maxWidth, constraints.maxHeight) {
            chosen.forEachIndexed { n, i -> placeables[i].place(from, tops[n].roundToInt()) }
        }
    }
}

@Composable
private fun BookmarkLabel(mark: Bookmark, params: ImpactParams, held: Boolean, onJump: () -> Unit) {
    Box(
        Modifier
            .semantics(mergeDescendants = true) {
                role = Role.Button
                onClick {
                    onJump()
                    true
                }
            }
            .padding(horizontal = 4.dp, vertical = 3.dp),
        contentAlignment = Alignment.CenterStart,
    ) {
        Txt(
            "${mark.titleIn(params)} ${clockText(mark.hours, params)}",
            size = 13.sp, shadow = true, weight = FontWeight.Medium, color = if (held) Ink.amber else Ink.text, maxLines = 1,
        )
    }
}
