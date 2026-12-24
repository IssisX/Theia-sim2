package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipRect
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
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Bookmark
import com.issisx.theia.model.EventKind
import kotlin.math.abs
import kotlin.math.roundToInt

internal val Bookmark.title: String
    get() = if (kind == EventKind.PEAK_IMPACT) "Impact" else "Re-impact"

/** What the finger is doing on the timeline: the moment under it, or null, and how much its drag is slowed. */
internal class Scrub {
    var hours by mutableStateOf<Double?>(null)
    var factor by mutableFloatStateOf(1f)

    /** Where the event names stand above the trace, so that a finger can take hold of one and drag on. */
    var names = emptyList<Name>()

    class Name(val left: Float, val right: Float, val hours: Double)
}

/**
 * The recording as a bar that can be dragged: shock heating as a filled trace, events as ticks, and the
 * playhead. Moving the finger away from the bar slows the drag. The trace starts [traceTop] below the
 * upper edge and ends [bottom] above the lower one, so the touch area can be taller than the drawing.
 */
@Composable
internal fun TimelineBar(screen: Screen, scrub: Scrub, traceTop: Dp, bottom: Dp, modifier: Modifier = Modifier) {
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
                stateDescription = "${formatHours(hours)} of ${formatHours(endHours)}"
                val at = if (endHours > 0) (hours / endHours).toFloat().coerceIn(0f, 1f) else 0f
                progressBarRangeInfo = ProgressBarRangeInfo(at, 0f..1f)
                setProgress {
                    scrubTo(it.coerceIn(0f, 1f) * end)
                    true
                }
            }
            .pointerInput(scrub) {
                awaitEachGesture {
                    val down = awaitFirstDown()
                    down.consume()
                    val width = size.width.toFloat()
                    val ticks = marks.map { if (end > 0) (it.hours / end).toFloat() * width else 0f }
                    val name = scrub.names.firstOrNull { down.position.y < traceTop.toPx() && down.position.x in it.left..it.right }
                    val hit = nearestMark(down.position.x, ticks, 10.dp.toPx())
                    var target = name?.hours ?: if (hit >= 0) marks[hit].hours else hoursAt(down.position.x, width, end)
                    var x = down.position.x
                    var moved = false
                    scrub.hours = target
                    scrubTo(target)
                    while (true) {
                        val change = awaitPointerEvent().changes.firstOrNull { it.id == down.id } ?: break
                        if (!change.pressed) break
                        val y = change.position.y
                        val away = if (y < 0) -y else (y - size.height).coerceAtLeast(0f)
                        scrub.factor = scrubFactor(away / density)
                        // A touch that snapped to an event stays there until it really moves.
                        if (!moved && abs(change.position.x - down.position.x) < viewConfiguration.touchSlop && scrub.factor == 1f) {
                            change.consume()
                            continue
                        }
                        moved = true
                        val next = scrubStep(target, change.position.x - x, width, end, scrub.factor)
                        x = change.position.x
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
        val base = size.height - bottom.toPx()
        val trace = Path()
        trace.moveTo(0f, base)
        if (shockCurve.size > 1) {
            for (i in shockCurve.indices) {
                val x = size.width * i / (shockCurve.size - 1)
                trace.lineTo(x, base - (base - top) * shockCurve[i].coerceIn(0f, 1f))
            }
        }
        trace.lineTo(size.width, base)
        trace.close()
        // Read here, while drawing, so a moving playhead does not recompose anything.
        val at = screen.playhead().coerceIn(0f, 1f) * size.width
        drawPath(trace, Ink.edge)
        clipRect(right = at) { drawPath(trace, Ink.faint) }
        drawPath(trace, Ink.soft, style = Stroke(1.dp.toPx()))
        drawLine(Ink.edge, Offset(0f, base), Offset(size.width, base), 2.dp.toPx())
        if (endHours > 0) {
            for (mark in bookmarks) {
                val x = (mark.hours / endHours).toFloat().coerceIn(0f, 1f) * size.width
                drawLine(Ink.text, Offset(x, top - 6.dp.toPx()), Offset(x, base), 1.dp.toPx())
            }
        }
        drawLine(Ink.amber, Offset(at, top - 6.dp.toPx()), Offset(at, base), 2.dp.toPx())
        drawCircle(Ink.amber, 6.dp.toPx(), Offset(at, base))
        drawCircle(Ink.black, 2.dp.toPx(), Offset(at, base))
    }
}

/** The bar with its events named above it and the time below; nothing until something has been recorded. */
@Composable
internal fun Timeline(screen: Screen, modifier: Modifier = Modifier) {
    val t = screen.state.telemetry
    if (t.endHours <= 0.0) return
    val scrub = remember { Scrub() }
    val shown = scrub.hours ?: t.hours
    Column(modifier.fillMaxWidth()) {
        Box(Modifier.fillMaxWidth().height(64.dp).padding(horizontal = 6.dp)) {
            TimelineBar(screen, scrub, traceTop = 24.dp, bottom = 6.dp, Modifier.fillMaxSize())
            BookmarkLabels(screen.state.bookmarks, t.endHours, scrub, screen.actions::scrubTo)
        }
        Row(Modifier.fillMaxWidth().padding(horizontal = 6.dp), verticalAlignment = Alignment.CenterVertically) {
            Txt(
                "${formatHours(shown)} / ${formatHours(maxOf(shown, t.endHours))}",
                size = 13.sp, weight = FontWeight.Medium, color = Ink.amber, maxLines = 1,
            )
            Txt(
                if (scrub.factor < 1f) "Fine ${paceText(scrub.factor)}" else "Shock heating",
                Modifier.weight(1f).padding(start = 12.dp),
                size = 11.sp, color = Ink.soft, maxLines = 1, align = TextAlign.End,
            )
        }
    }
}

/** Event names above the trace, pushed apart so they never cover each other. The bar below takes their touches. */
@Composable
private fun BookmarkLabels(bookmarks: List<Bookmark>, endHours: Double, scrub: Scrub, onJump: (Double) -> Unit) {
    Layout(
        content = { for (mark in bookmarks) BookmarkLabel(mark, held = scrub.hours == mark.hours) { onJump(mark.hours) } },
        modifier = Modifier.fillMaxWidth().height(24.dp),
    ) { measurables, constraints ->
        val width = constraints.maxWidth
        val height = constraints.maxHeight
        val placeables = measurables.map { it.measure(Constraints(maxHeight = height, minHeight = height)) }
        val gap = 8.dp.toPx()
        val widths = placeables.map { it.width.toFloat() }
        val chosen = fittingLabels(bookmarks.map { it.strength }, widths, width.toFloat(), gap)
            .sortedBy { bookmarks[it].hours }
        val centers = chosen.map {
            if (endHours > 0) (bookmarks[it].hours / endHours).toFloat().coerceIn(0f, 1f) * width else 0f
        }
        val lefts = placeLabels(centers, chosen.map { widths[it] }, width.toFloat(), gap)
        scrub.names = chosen.mapIndexed { n, i -> Scrub.Name(lefts[n], lefts[n] + widths[i], bookmarks[i].hours) }
        layout(width, height) {
            chosen.forEachIndexed { n, i -> placeables[i].place(lefts[n].roundToInt(), 0) }
        }
    }
}

@Composable
private fun BookmarkLabel(mark: Bookmark, held: Boolean, onJump: () -> Unit) {
    Box(
        Modifier
            .semantics(mergeDescendants = true) {
                role = Role.Button
                onClick {
                    onJump()
                    true
                }
            }
            .padding(horizontal = 4.dp),
        contentAlignment = Alignment.TopCenter,
    ) {
        Txt(
            "${mark.title} ${formatHours(mark.hours)}",
            size = 11.sp, weight = FontWeight.Medium, color = if (held) Ink.amber else Ink.text, maxLines = 1,
        )
    }
}
