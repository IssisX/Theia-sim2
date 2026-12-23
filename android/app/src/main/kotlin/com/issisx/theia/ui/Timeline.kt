package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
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
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.setProgress
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Bookmark
import com.issisx.theia.model.EventKind
import kotlin.math.roundToInt

private val Bookmark.title: String
    get() = if (kind == EventKind.PEAK_IMPACT) "Impact" else "Re-impact"

/**
 * The recording: shock heating as a filled trace, events as labeled ticks, and a
 * playhead that can be dragged. Moving the finger away from the bar slows the drag.
 */
@Composable
internal fun Timeline(
    hours: Double,
    endHours: Double,
    bookmarks: List<Bookmark>,
    shockCurve: List<Float>,
    playhead: () -> Float,
    onScrub: (Double) -> Unit,
    modifier: Modifier = Modifier,
    barHeight: Int = 68,
) {
    val end by rememberUpdatedState(endHours)
    val marks by rememberUpdatedState(bookmarks)
    val now by rememberUpdatedState(hours)
    val scrub by rememberUpdatedState(onScrub)
    var dragged by remember { mutableStateOf<Double?>(null) }
    var factor by remember { mutableFloatStateOf(1f) }
    val shown = dragged ?: hours

    Column(modifier.fillMaxWidth()) {
        Box(Modifier.fillMaxWidth().height(barHeight.dp).padding(horizontal = 6.dp)) {
            Canvas(
                Modifier
                    .fillMaxSize()
                    .semantics {
                        contentDescription = "Timeline"
                        stateDescription = "${formatHours(hours)} of ${formatHours(endHours)}"
                        val at = if (endHours > 0) (hours / endHours).toFloat().coerceIn(0f, 1f) else 0f
                        progressBarRangeInfo = ProgressBarRangeInfo(at, 0f..1f)
                        setProgress {
                            scrub(it.coerceIn(0f, 1f) * end)
                            true
                        }
                    }
                    .pointerInput(Unit) {
                        awaitEachGesture {
                            val down = awaitFirstDown()
                            down.consume()
                            val width = size.width.toFloat()
                            val ticks = marks.map { if (end > 0) (it.hours / end).toFloat() * width else 0f }
                            val hit = nearestMark(down.position.x, ticks, 10.dp.toPx())
                            var target = if (hit >= 0) marks[hit].hours else hoursAt(down.position.x, width, end)
                            var x = down.position.x
                            var moved = false
                            dragged = target
                            scrub(target)
                            while (true) {
                                val change = awaitPointerEvent().changes.firstOrNull { it.id == down.id } ?: break
                                if (!change.pressed) break
                                val y = change.position.y
                                val away = if (y < 0) -y else (y - size.height).coerceAtLeast(0f)
                                factor = scrubFactor(away / density)
                                // A touch that snapped to an event stays there until it really moves.
                                if (!moved && kotlin.math.abs(change.position.x - down.position.x) < viewConfiguration.touchSlop && factor == 1f) {
                                    change.consume()
                                    continue
                                }
                                moved = true
                                val next = scrubStep(target, change.position.x - x, width, end, factor)
                                x = change.position.x
                                change.consume()
                                if (next != target) {
                                    target = next
                                    dragged = next
                                    scrub(next)
                                }
                            }
                            dragged = null
                            factor = 1f
                        }
                    },
            ) {
                val top = 24.dp.toPx()
                val base = size.height - 2.dp.toPx()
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
                val at = playhead().coerceIn(0f, 1f) * size.width
                drawPath(trace, Ink.edge)
                clipRect(right = at) { drawPath(trace, Ink.faint) }
                drawPath(trace, Ink.soft, style = Stroke(1.dp.toPx()))
                drawLine(Ink.edge, Offset(0f, base), Offset(size.width, base), 2.dp.toPx())
                if (endHours > 0) {
                    for (mark in bookmarks) {
                        val x = (mark.hours / endHours).toFloat().coerceIn(0f, 1f) * size.width
                        drawLine(Ink.text, Offset(x, 17.dp.toPx()), Offset(x, base), 1.dp.toPx())
                    }
                }
                drawLine(Ink.amber, Offset(at, 16.dp.toPx()), Offset(at, size.height), 2.dp.toPx())
                drawCircle(Ink.amber, 6.dp.toPx(), Offset(at, base - 4.dp.toPx()))
                drawCircle(Ink.black, 2.dp.toPx(), Offset(at, base - 4.dp.toPx()))
            }
            BookmarkLabels(bookmarks, endHours) { scrub(it) }
        }
        Row(Modifier.fillMaxWidth().padding(horizontal = 6.dp), verticalAlignment = Alignment.CenterVertically) {
            Txt(
                "${formatHours(shown)} / ${formatHours(maxOf(shown, endHours))}",
                size = 13.sp, weight = FontWeight.Medium, color = Ink.amber, maxLines = 1,
            )
            Txt(
                when {
                    factor < 1f -> "Fine scrub ${paceText(factor)}"
                    dragged != null -> "Slide up to scrub finely"
                    else -> "Shock heating"
                },
                Modifier.weight(1f).padding(start = 12.dp),
                size = 11.sp, color = Ink.soft, maxLines = 1, align = TextAlign.End,
            )
        }
    }
}

/** Event names above the trace, pushed apart so they never cover each other. */
@Composable
private fun BookmarkLabels(bookmarks: List<Bookmark>, endHours: Double, onJump: (Double) -> Unit) {
    Layout(
        content = { for (mark in bookmarks) BookmarkLabel(mark) { onJump(mark.hours) } },
        modifier = Modifier.fillMaxWidth().height(Touch),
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
        layout(width, height) {
            chosen.forEachIndexed { n, i -> placeables[i].place(lefts[n].roundToInt(), 0) }
        }
    }
}

@Composable
private fun BookmarkLabel(mark: Bookmark, onClick: () -> Unit) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Box(
        Modifier.press(interaction, onClick = onClick).padding(horizontal = 4.dp),
        contentAlignment = Alignment.TopCenter,
    ) {
        Txt(
            "${mark.title} ${formatHours(mark.hours)}",
            size = 11.sp, weight = FontWeight.Medium, color = if (pressed) Ink.amber else Ink.text, maxLines = 1,
        )
    }
}

/** The timeline of the current state; nothing until something has been recorded. */
@Composable
internal fun RecordedTimeline(screen: Screen, modifier: Modifier = Modifier, barHeight: Int = 68) {
    val state = screen.state
    if (state.telemetry.endHours <= 0.0) return
    Timeline(
        state.telemetry.hours, state.telemetry.endHours, state.bookmarks, state.shockCurve,
        screen.playhead, screen.actions::scrubTo, modifier, barHeight,
    )
}
