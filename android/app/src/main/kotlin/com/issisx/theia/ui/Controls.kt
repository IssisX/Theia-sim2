package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathOperation
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.layout.Placeable
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.ProgressBarRangeInfo
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.progressBarRangeInfo
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.setProgress
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay

internal val Corner = RoundedCornerShape(6.dp)
/** Height of the controls that stay on the picture. */
internal val Touch = 44.dp

/** Height of a control inside a panel, where rows of them have to leave room for the picture. */
internal val Cell = 34.dp

/** A size that has to hold words, which grow with the text size set in Android. */
internal val Dp.forWords: Dp
    @Composable get() = this * LocalDensity.current.fontScale.coerceAtLeast(1f)

/** Space between controls inside a panel. */
internal val Gap = 4.dp

/** A dark panel with a hairline border. */
internal fun Modifier.panel(color: Color = Ink.panel): Modifier =
    this.clip(Corner).background(color, Corner).border(1.dp, Ink.line, Corner)

/** Swallows touches so they do not reach the picture behind a panel. */
internal fun Modifier.blockTouches(): Modifier = this.pointerInput(Unit) { detectTapGestures { } }

/** A click with no ripple; [pressed] is drawn by the caller. */
@Composable
internal fun Modifier.press(
    interaction: MutableInteractionSource,
    enabled: Boolean = true,
    role: Role = Role.Button,
    onClick: () -> Unit,
): Modifier = this.clickable(interaction, indication = null, enabled = enabled, role = role, onClick = onClick)

internal enum class ButtonKind { PRIMARY, NORMAL, DANGER, QUIET }

@Composable
internal fun Button(
    label: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    kind: ButtonKind = ButtonKind.NORMAL,
    enabled: Boolean = true,
    height: Dp = Cell,
    size: TextUnit = 12.sp,
    icon: Glyph? = null,
) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val fill = when (kind) {
        ButtonKind.PRIMARY -> if (pressed) Ink.amberPressed else Ink.amber
        ButtonKind.QUIET -> Ink.field(pressed)
        else -> if (pressed) Ink.raised else Ink.panel
    }
    val content = when {
        !enabled -> Ink.faint
        kind == ButtonKind.PRIMARY -> Ink.black
        kind == ButtonKind.DANGER -> Ink.red
        kind == ButtonKind.QUIET -> Ink.soft
        else -> Ink.text
    }
    val outline = when (kind) {
        ButtonKind.PRIMARY -> fill
        ButtonKind.DANGER -> Ink.red
        ButtonKind.QUIET -> Color.Transparent
        ButtonKind.NORMAL -> Ink.edge
    }
    Row(
        modifier
            .height(height)
            .clip(Corner)
            .background(fill, Corner)
            .border(1.dp, outline, Corner)
            .press(interaction, enabled, onClick = onClick)
            .padding(horizontal = 8.dp),
        horizontalArrangement = Arrangement.Center,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (icon != null) {
            Icon(icon, content, 14.dp)
            Spacer(Modifier.width(6.dp))
        }
        Txt(label, size = size, color = content, weight = FontWeight.Medium, maxLines = 1)
    }
}

/** For things that cannot be undone: the first press only sets this, for three seconds, and a second one acts. */
@Composable
internal fun rememberArmed(): MutableState<Boolean> {
    val armed = remember { mutableStateOf(false) }
    LaunchedEffect(armed.value) {
        if (armed.value) {
            delay(3000)
            armed.value = false
        }
    }
    return armed
}

/** A button that only acts on a second press. */
@Composable
internal fun ConfirmButton(
    label: String, onConfirm: () -> Unit, modifier: Modifier = Modifier, kind: ButtonKind = ButtonKind.NORMAL,
    height: Dp = Cell, size: TextUnit = 12.sp,
) {
    var armed by rememberArmed()
    Button(
        if (armed) "Tap again" else label,
        {
            if (armed) onConfirm()
            armed = !armed
        },
        modifier,
        kind = if (armed) ButtonKind.DANGER else kind,
        height = height, size = size,
    )
}

/** A square button that shows only a drawn symbol. */
@Composable
internal fun IconButton(
    icon: Glyph,
    description: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    selected: Boolean = false,
    enabled: Boolean = true,
    outlined: Boolean = true,
    width: Dp = Touch,
    height: Dp = Touch,
    tint: Color? = null,
    /** On solid amber, for the one thing to press next. */
    primary: Boolean = false,
    /** Take the width offered instead of [width], which stays the least. */
    fill: Boolean = false,
) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val color = when {
        !enabled -> Ink.edge
        primary -> Ink.black
        selected -> Ink.amber
        else -> tint ?: Ink.text
    }
    Box(
        modifier
            .then(if (fill) Modifier.widthIn(min = width).height(height) else Modifier.size(width, height))
            .clip(Corner)
            .background(if (primary) (if (pressed) Ink.amberPressed else Ink.amber) else if (pressed) Ink.raised else Color.Transparent, Corner)
            .border(1.dp, if (selected) Ink.amber else if (outlined) Ink.edge else Color.Transparent, Corner)
            .semantics {
                contentDescription = description
                this.selected = selected
            }
            .press(interaction, enabled, onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Icon(icon, color, 16.dp)
    }
}

/** Choices of which one is in force: each on a field of its own, or nobody sees that it can be pressed. */
@Composable
internal fun Segments(columns: Int, modifier: Modifier = Modifier, content: @Composable () -> Unit) =
    FitGrid(columns, modifier, gap = 2.dp, content = content)

/** One choice in [Segments]. */
@Composable
internal fun Segment(
    label: String,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    mono: Boolean = false,
    role: Role = Role.RadioButton,
    enabled: Boolean = true,
) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Box(
        modifier
            .height(30.dp)
            .clip(Corner)
            .background(if (!enabled) Color.Transparent else if (selected) Ink.picked else Ink.field(pressed))
            .semantics { this.selected = selected }
            .press(interaction, enabled, role, onClick)
            .padding(horizontal = 8.dp),
        contentAlignment = Alignment.CenterStart,
    ) {
        Txt(
            label, size = 13.sp, mono = mono, maxLines = 1, shadow = true,
            color = if (!enabled) Ink.faint else if (selected) Ink.text else Ink.soft,
            weight = if (selected) FontWeight.SemiBold else FontWeight.Medium,
        )
    }
}

/**
 * Something that is on or off by itself: a box to tick and what it stands for. Where it would change nothing it is not [enabled]:
 * it stays in its place, gray and without a tick, and the page says why.
 */
@Composable
internal fun Tick(label: String, on: Boolean, onClick: () -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Row(
        modifier
            .height(30.dp)
            .clip(Corner)
            .background(if (enabled) Ink.field(pressed) else Color.Transparent)
            .semantics { selected = on && enabled }
            .press(interaction, enabled, Role.Checkbox, onClick)
            .padding(start = 7.dp, end = 4.dp),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        TickBox(on && enabled, 15.dp, if (enabled) Ink.faint else Ink.edge)
        Txt(label, size = 12.sp, shadow = true, color = if (!enabled) Ink.faint else if (on) Ink.text else Ink.soft, weight = FontWeight.Medium, maxLines = 1)
    }
}

@Composable
internal fun TickBox(on: Boolean, size: Dp, edge: Color = Ink.faint) {
    val shape = RoundedCornerShape(4.dp)
    Box(
        Modifier.size(size).background(if (on) Ink.amber else Color.Transparent, shape).border(1.5.dp, if (on) Ink.amber else edge, shape),
        contentAlignment = Alignment.Center,
    ) { if (on) Icon(Glyph.CHECK, Ink.black, size * 0.7f) }
}

/**
 * Choices side by side, at most [columns] in a row. Before a word would be cut, short choices give
 * width to long ones, and when that is not enough the choices wrap into more rows, [between] them this much.
 * [more] is about the choice at place [open] and stands right below the row that this one has got into, over the full width.
 */
@Composable
internal fun FitGrid(
    columns: Int,
    modifier: Modifier = Modifier,
    gap: Dp = Gap,
    between: Dp = gap,
    open: Int = -1,
    more: @Composable () -> Unit = {},
    content: @Composable () -> Unit,
) {
    Layout(listOf(content, more), modifier) { (cells, about), constraints ->
        val space = gap.roundToPx()
        val under = between.roundToPx()
        val need = cells.map { it.maxIntrinsicWidth(Constraints.Infinity) }
        val lines = mutableListOf<List<Placeable>>()
        var next = 0
        for (widths in fitRows(need, columns, constraints.maxWidth, space)) {
            val first = next
            lines += widths.map { cells[next++].measure(Constraints.fixedWidth(it)) }
            if (open in first until next) about.mapTo(lines) { listOf(it.measure(Constraints(maxWidth = constraints.maxWidth))) }
        }
        layout(constraints.maxWidth, lines.sumOf { line -> line.maxOf { it.height } } + under * maxOf(lines.size - 1, 0)) {
            var y = 0
            for (line in lines) {
                var x = 0
                for (cell in line) {
                    cell.placeRelative(x, y)
                    x += cell.width + space
                }
                y += line.maxOf { it.height } + under
            }
        }
    }
}

/** The cell widths of every row, for cells that [need] these widths: the fewest rows that hold them all. */
internal fun fitRows(need: List<Int>, columns: Int, width: Int, space: Int): List<List<Int>> {
    if (need.isEmpty()) return emptyList()
    fun inRow(rows: Int) = (need.size + rows - 1) / rows
    var rows = inRow(columns.coerceAtLeast(1))
    while (rows < need.size && need.chunked(inRow(rows)).any { it.sum() + space * (it.size - 1) > width }) rows++
    val slots = inRow(rows)
    val free = width - space * (slots - 1)
    val even = List(slots) { free * (it + 1) / slots - free * it / slots }
    return need.chunked(slots).map { row ->
        if (need.max() <= even.min()) {
            even.take(row.size)
        } else {
            val spare = width - space * (row.size - 1) - row.sum()
            row.mapIndexed { i, w -> (w + spare * (i + 1) / row.size - spare * i / row.size).coerceIn(0, width) }
        }
    }
}

/**
 * A slider: name and value on top of the track, and no box, which is what buttons have. Sideways drags set it, vertical ones are
 * left to the scrolling panel around it. A tap sets it too, or, with [onStep], moves it one step: down on
 * the left half, up on the right half. A [bare] one is only the track, for where the value stands large above it.
 */
@Composable
internal fun ValueBar(
    label: String,
    value: String,
    description: String,
    fraction: Float,
    onChange: (Float) -> Unit,
    modifier: Modifier = Modifier,
    onRelease: () -> Unit = {},
    muted: Boolean = false,
    /** Marks this many evenly spaced choices. */
    stops: Int = 0,
    height: Dp = Cell,
    bare: Boolean = false,
    knob: Dp = 5.dp,
    /** A stretch of the track that stands out. Then only that and the knob are bright, not all up to the knob. */
    zone: ClosedFloatingPointRange<Float>? = null,
    canStep: (Int) -> Boolean = { true },
    onStep: ((Int) -> Unit)? = null,
) {
    val change by rememberUpdatedState(onChange)
    val release by rememberUpdatedState(onRelease)
    val inset = if (bare && onStep != null) 26.dp else 10.dp
    Box(
        modifier
            .height(height)
            .clip(Corner)
            .semantics {
                contentDescription = description
                stateDescription = value
                progressBarRangeInfo = ProgressBarRangeInfo(fraction, 0f..1f)
                setProgress {
                    change(it.coerceIn(0f, 1f))
                    release()
                    true
                }
            }
            .pointerInput(onStep == null) {
                if (onStep == null) detectTapGestures { at ->
                    val pad = inset.toPx()
                    change(((at.x - pad) / (size.width - 2 * pad)).coerceIn(0f, 1f))
                    release()
                }
            }
            .pointerInput(Unit) {
                fun at(x: Float) {
                    val pad = inset.toPx()
                    change(((x - pad) / (size.width - 2 * pad)).coerceIn(0f, 1f))
                }
                detectHorizontalDragGestures(
                    onDragStart = { at(it.x) },
                    onDragEnd = { release() },
                    onDragCancel = { release() },
                ) { pointer, _ ->
                    pointer.consume()
                    at(pointer.position.x)
                }
            },
    ) {
        if (onStep != null) {
            Row(Modifier.matchParentSize()) {
                for (step in listOf(-1, 1)) {
                    val interaction = remember { MutableInteractionSource() }
                    val pressed by interaction.collectIsPressedAsState()
                    val enabled = canStep(step)
                    Box(
                        Modifier
                            .weight(1f)
                            .fillMaxHeight()
                            .background(if (pressed) Ink.line else Color.Transparent)
                            .semantics { contentDescription = (if (step < 0) "Lower " else "Raise ") + description }
                            .press(interaction, enabled) { onStep(step) }
                            .padding(start = 4.dp, end = 4.dp, bottom = if (bare) 0.dp else 8.dp),
                        contentAlignment = if (step < 0) Alignment.CenterStart else Alignment.CenterEnd,
                    ) {
                        Icon(if (step < 0) Glyph.MINUS else Glyph.PLUS, if (enabled) Ink.soft else Ink.edge, if (bare) 11.dp else 9.dp)
                    }
                }
            }
        }
        if (!bare) Row(
            Modifier.fillMaxWidth().padding(horizontal = if (onStep != null) 21.dp else 10.dp).padding(top = (height - 30.dp) / 2),
            horizontalArrangement = Arrangement.spacedBy(4.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Txt(label, Modifier.weight(1f), size = 11.sp, color = Ink.soft, maxLines = 1)
            Txt(value, size = 13.sp, weight = FontWeight.Medium, maxLines = 1)
        }
        Canvas(Modifier.matchParentSize()) {
            val pad = inset.toPx()
            val y = if (bare) size.height / 2 else size.height - 8.dp.toPx()
            val x = pad + (size.width - 2 * pad) * fraction.coerceIn(0f, 1f)
            val thick = knob.toPx() * 0.4f
            val color = if (muted) Ink.soft else Ink.amber
            drawLine(Ink.edge, Offset(pad, y), Offset(size.width - pad, y), thick, StrokeCap.Round)
            if (zone == null) drawLine(color, Offset(pad, y), Offset(x, y), thick, StrokeCap.Round)
            else {
                val (from, to) = listOf(zone.start, zone.endInclusive).map { pad + (size.width - 2 * pad) * it.coerceIn(0f, 1f) }
                val high = knob.toPx() * 2 + 6.dp.toPx()
                val at = Offset(from - knob.toPx(), y - high / 2)
                val slot = Size(to - from + 2 * knob.toPx(), high)
                drawRoundRect(Ink.moon.copy(alpha = 0.22f), at, slot, CornerRadius(high / 2))
                drawRoundRect(Ink.moon, at, slot, CornerRadius(high / 2), style = Stroke(1.5.dp.toPx()))
            }
            for (i in 0 until stops) {
                val at = pad + (size.width - 2 * pad) * i / (stops - 1)
                drawCircle(if (at <= x) color else Ink.edge, 2.5.dp.toPx(), Offset(at, y))
            }
            drawCircle(color, knob.toPx(), Offset(x, y))
        }
    }
}

/** Items in [columns] or fewer, see [FitGrid], with more about the one that is [open]. [fill]: a last row that is short of items has the full width. */
@Composable
internal fun <T> OpeningList(
    items: List<T>,
    columns: Int,
    open: T?,
    gap: Dp = Gap,
    fill: Boolean = false,
    cell: @Composable (T) -> Unit,
    more: @Composable (T) -> Unit,
) {
    val between = if (gap == Gap) Gap else 0.dp
    Column(verticalArrangement = Arrangement.spacedBy(between)) {
        for (row in items.chunked(columns)) {
            val at = row.indexOf(open)
            FitGrid(columns, Modifier.fillMaxWidth(), gap, between, at, { if (at >= 0) more(row[at]) }) {
                for (item in row) cell(item)
                if (!fill) repeat(columns - row.size) { Spacer(Modifier) }
            }
        }
    }
}

/** The name of a group, and beside it what a tap in there does. */
@Composable
internal fun Heading(text: String, modifier: Modifier = Modifier, trailing: String? = null) {
    Row(modifier.fillMaxWidth().padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        Title(text, Modifier.weight(1f))
        if (trailing != null) Txt(trailing, size = 11.sp, color = Ink.soft, maxLines = 1)
    }
}

@Composable
internal fun Hairline(modifier: Modifier = Modifier) {
    Box(modifier.fillMaxWidth().height(1.dp).background(Ink.line))
}

// Symbols, drawn so they do not depend on what the fonts contain.

internal enum class Glyph {
    PLAY, PAUSE, BACKWARD, MINUS, PLUS, DICE, CLOSE, DOWN, UP, CHECK, MOON, SETUP, LOOK, DATA, RUNS,
}

@Composable
internal fun Icon(glyph: Glyph, color: Color, size: Dp, modifier: Modifier = Modifier) {
    Canvas(modifier.size(size)) { draw(glyph, color) }
}

private fun DrawScope.draw(glyph: Glyph, color: Color) {
    val w = size.width
    val h = size.height
    val t = w * 0.12f
    fun line(x0: Float, y0: Float, x1: Float, y1: Float) =
        drawLine(color, Offset(x0 * w, y0 * h), Offset(x1 * w, y1 * h), t, StrokeCap.Round)
    fun shape(vararg p: Float) = drawPath(
        Path().apply {
            moveTo(p[0] * w, p[1] * h)
            for (i in 2 until p.size step 2) lineTo(p[i] * w, p[i + 1] * h)
            close()
        },
        color,
    )
    when (glyph) {
        Glyph.PLAY -> shape(0.2f, 0.08f, 0.92f, 0.5f, 0.2f, 0.92f)
        Glyph.BACKWARD -> shape(0.8f, 0.08f, 0.08f, 0.5f, 0.8f, 0.92f)
        Glyph.PAUSE -> {
            drawRect(color, Offset(0.18f * w, 0.1f * h), Size(0.22f * w, 0.8f * h))
            drawRect(color, Offset(0.6f * w, 0.1f * h), Size(0.22f * w, 0.8f * h))
        }
        Glyph.MINUS -> line(0.12f, 0.5f, 0.88f, 0.5f)
        Glyph.PLUS -> {
            line(0.12f, 0.5f, 0.88f, 0.5f)
            line(0.5f, 0.12f, 0.5f, 0.88f)
        }
        Glyph.CLOSE -> {
            line(0.18f, 0.18f, 0.82f, 0.82f)
            line(0.82f, 0.18f, 0.18f, 0.82f)
        }
        Glyph.DICE -> {
            drawRoundRect(color, Offset(0.06f * w, 0.06f * h), Size(0.88f * w, 0.88f * h), CornerRadius(w * 0.18f), style = Stroke(t))
            for ((x, y) in listOf(0.32f to 0.32f, 0.68f to 0.68f, 0.5f to 0.5f, 0.68f to 0.32f, 0.32f to 0.68f)) {
                drawCircle(color, w * 0.07f, Offset(x * w, y * h))
            }
        }
        Glyph.DOWN -> {
            line(0.1f, 0.3f, 0.5f, 0.7f)
            line(0.5f, 0.7f, 0.9f, 0.3f)
        }
        Glyph.UP -> {
            line(0.1f, 0.7f, 0.5f, 0.3f)
            line(0.5f, 0.3f, 0.9f, 0.7f)
        }
        Glyph.CHECK -> {
            line(0.1f, 0.55f, 0.4f, 0.82f)
            line(0.4f, 0.82f, 0.9f, 0.2f)
        }
        Glyph.MOON -> {
            val disk = Path().apply { addOval(Rect(0.06f * w, 0.06f * h, 0.94f * w, 0.94f * h)) }
            val bite = Path().apply { addOval(Rect(0.38f * w, -0.06f * h, 1.18f * w, 0.74f * h)) }
            drawPath(Path.combine(PathOperation.Difference, disk, bite), color)
        }
        // Three sliders, an eye, a chart, a stack of cards.
        Glyph.SETUP -> for ((y, x) in listOf(0.18f to 0.68f, 0.5f to 0.3f, 0.82f to 0.6f)) {
            line(0.06f, y, 0.94f, y)
            drawCircle(color, w * 0.14f, Offset(x * w, y * h))
        }
        Glyph.LOOK -> {
            val lids = Path().apply {
                moveTo(0.03f * w, 0.5f * h)
                cubicTo(0.34f * w, 0.11f * h, 0.66f * w, 0.11f * h, 0.97f * w, 0.5f * h)
                cubicTo(0.66f * w, 0.89f * h, 0.34f * w, 0.89f * h, 0.03f * w, 0.5f * h)
                close()
            }
            drawPath(lids, color, style = Stroke(t))
            drawCircle(color, w * 0.16f, center)
        }
        Glyph.DATA -> for ((x, top) in listOf(0.18f to 0.55f, 0.5f to 0.1f, 0.82f to 0.35f)) {
            drawLine(color, Offset(x * w, top * h), Offset(x * w, 0.92f * h), w * 0.2f)
        }
        Glyph.RUNS -> {
            drawRoundRect(color, Offset(0.06f * w, 0.4f * h), Size(0.88f * w, 0.54f * h), CornerRadius(w * 0.1f), style = Stroke(t))
            line(0.16f, 0.22f, 0.84f, 0.22f)
            line(0.28f, 0.05f, 0.72f, 0.05f)
        }
    }
}
