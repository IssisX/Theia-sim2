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
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.Layout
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
import androidx.compose.ui.text.style.TextAlign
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

/** A width that has to hold words, which grow with the text size set in Android. */
internal val Dp.forWords: Dp
    @Composable get() = this * LocalDensity.current.fontScale.coerceAtLeast(1f)

/** As many of these columns as have room for their words. */
@Composable
internal fun columnsForWords(columns: Int): Int = (columns / LocalDensity.current.fontScale.coerceAtLeast(1f)).toInt().coerceAtLeast(1)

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
        ButtonKind.PRIMARY -> if (pressed) Color(0xFFD99F2C) else Ink.amber
        ButtonKind.QUIET -> if (pressed) Ink.raised else Color.Transparent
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
internal fun ConfirmButton(label: String, onConfirm: () -> Unit, modifier: Modifier = Modifier, kind: ButtonKind = ButtonKind.NORMAL) {
    var armed by rememberArmed()
    Button(
        if (armed) "Tap again" else label,
        {
            if (armed) onConfirm()
            armed = !armed
        },
        modifier,
        kind = if (armed) ButtonKind.DANGER else kind,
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
    /** Take the width offered instead of [width], which stays the least. */
    fill: Boolean = false,
) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val color = when {
        !enabled -> Ink.edge
        selected -> Ink.amber
        else -> tint ?: Ink.text
    }
    Box(
        modifier
            .then(if (fill) Modifier.widthIn(min = width).height(height) else Modifier.size(width, height))
            .clip(Corner)
            .background(if (pressed) Ink.raised else Color.Transparent, Corner)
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

/**
 * One choice in a row of choices. The selected one has an amber outline and amber text,
 * so it is told apart by more than color.
 */
@Composable
internal fun Chip(
    label: String,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    mono: Boolean = false,
    size: TextUnit = 12.sp,
    height: Dp = Cell,
    role: Role = Role.Tab,
    inner: Dp = 3.dp,
) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Box(
        modifier
            .height(height)
            .clip(Corner)
            .background(if (pressed) Ink.line else Ink.raised, Corner)
            .border(1.dp, if (selected) Ink.amber else Color.Transparent, Corner)
            .semantics { this.selected = selected }
            .press(interaction, role = role, onClick = onClick)
            .padding(horizontal = inner),
        contentAlignment = Alignment.Center,
    ) {
        Txt(
            label,
            size = size,
            color = if (selected) Ink.amber else Ink.soft,
            weight = if (selected) FontWeight.SemiBold else FontWeight.Medium,
            mono = mono,
            maxLines = 1,
            align = TextAlign.Center,
        )
    }
}

/**
 * Choices side by side, at most [columns] in a row. Before a word would be cut, short choices give
 * width to long ones, and when that is not enough the choices wrap into more rows.
 */
@Composable
internal fun FitGrid(columns: Int, modifier: Modifier = Modifier, gap: Dp = Gap, content: @Composable () -> Unit) {
    Layout(content, modifier) { cells, constraints ->
        val space = gap.roundToPx()
        val need = cells.map { it.maxIntrinsicWidth(Constraints.Infinity) }
        val rows = fitRows(need, columns, constraints.maxWidth, space)
        var next = 0
        val lines = rows.map { widths -> widths.map { cells[next++].measure(Constraints.fixedWidth(it)) } }
        layout(constraints.maxWidth, lines.sumOf { line -> line.maxOf { it.height } } + space * maxOf(lines.size - 1, 0)) {
            var y = 0
            for (line in lines) {
                var x = 0
                for (cell in line) {
                    cell.placeRelative(x, y)
                    x += cell.width + space
                }
                y += line.maxOf { it.height } + space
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

/** Equal-width cells, wrapped to [columns] per row. */
@Composable
internal fun <T> ChoiceGrid(
    items: List<T>,
    columns: Int,
    modifier: Modifier = Modifier,
    gap: Dp = Gap,
    cell: @Composable (T, Modifier) -> Unit,
) {
    Column(modifier, verticalArrangement = Arrangement.spacedBy(gap)) {
        for (row in items.chunked(columns.coerceAtLeast(1))) {
            Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(gap)) {
                for (item in row) cell(item, Modifier.weight(1f))
                repeat(columns - row.size) { Spacer(Modifier.weight(1f)) }
            }
        }
    }
}

/**
 * A slider in one flat cell: name and value on top of the track. Sideways drags set it, vertical ones are
 * left to the scrolling panel around it. A tap sets it too, or, with [onStep], moves it one step: down on
 * the left half, up on the right half.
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
    canStep: (Int) -> Boolean = { true },
    onStep: ((Int) -> Unit)? = null,
) {
    val change by rememberUpdatedState(onChange)
    val release by rememberUpdatedState(onRelease)
    val inset = 10.dp
    Box(
        modifier
            .height(height)
            .clip(Corner)
            .background(Ink.raised, Corner)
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
                            .padding(start = 7.dp, end = 7.dp, bottom = 8.dp),
                        contentAlignment = if (step < 0) Alignment.CenterStart else Alignment.CenterEnd,
                    ) {
                        Icon(if (step < 0) Glyph.MINUS else Glyph.PLUS, if (enabled) Ink.soft else Ink.edge, 9.dp)
                    }
                }
            }
        }
        Row(
            Modifier.fillMaxWidth().padding(horizontal = if (onStep != null) 21.dp else 10.dp).padding(top = (height - 30.dp) / 2),
            horizontalArrangement = Arrangement.spacedBy(4.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Txt(label, Modifier.weight(1f), size = 11.sp, color = Ink.soft, maxLines = 1)
            Txt(value, size = 13.sp, weight = FontWeight.Medium, maxLines = 1)
        }
        Canvas(Modifier.matchParentSize()) {
            val pad = inset.toPx()
            val y = size.height - 8.dp.toPx()
            val x = pad + (size.width - 2 * pad) * fraction.coerceIn(0f, 1f)
            val thick = 2.dp.toPx()
            val color = if (muted) Ink.soft else Ink.amber
            drawLine(Ink.edge, Offset(pad, y), Offset(size.width - pad, y), thick, StrokeCap.Round)
            drawLine(color, Offset(pad, y), Offset(x, y), thick, StrokeCap.Round)
            for (i in 0 until stops) {
                val at = pad + (size.width - 2 * pad) * i / (stops - 1)
                drawCircle(if (at <= x) color else Ink.edge, 2.5.dp.toPx(), Offset(at, y))
            }
            drawCircle(color, 5.dp.toPx(), Offset(x, y))
        }
    }
}

/** Items in [columns], with more about the one that is [open] right below its row, over the full width. */
@Composable
internal fun <T> OpeningList(
    items: List<T>,
    columns: Int,
    open: T?,
    cell: @Composable (T, Modifier) -> Unit,
    more: @Composable (T) -> Unit,
) {
    Column(verticalArrangement = Arrangement.spacedBy(Gap)) {
        for (row in items.chunked(columns)) {
            ChoiceGrid(row, columns, cell = cell)
            if (open != null && open in row) more(open)
        }
    }
}

/** A small heading above a group of controls. */
@Composable
internal fun Heading(text: String, modifier: Modifier = Modifier, trailing: String? = null) {
    Row(modifier.fillMaxWidth().padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        Txt(text, size = 11.sp, color = Ink.soft, weight = FontWeight.SemiBold, modifier = Modifier.weight(1f))
        if (trailing != null) Txt(trailing, size = 11.sp, color = Ink.soft, maxLines = 1)
    }
}

@Composable
internal fun Hairline(modifier: Modifier = Modifier) {
    Box(modifier.fillMaxWidth().height(1.dp).background(Ink.line))
}

// Symbols, drawn so they do not depend on what the fonts contain.

internal enum class Glyph {
    PLAY, PAUSE, BACKWARD, MINUS, PLUS, DICE, CLOSE, MENU, VIBRATION, STILL, DOWN, UP,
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
        Glyph.MENU -> for (y in listOf(0.18f, 0.5f, 0.82f)) line(0.06f, y, 0.94f, y)
        Glyph.VIBRATION, Glyph.STILL -> {
            drawRoundRect(color, Offset(0.31f * w, 0.06f * h), Size(0.38f * w, 0.88f * h), CornerRadius(w * 0.1f), style = Stroke(t))
            if (glyph == Glyph.STILL) {
                line(0.04f, 0.96f, 0.96f, 0.04f)
            } else {
                for ((x, reach) in listOf(0.1f to 0.22f, -0.08f to 0.1f)) {
                    line(x, 0.5f - reach, x, 0.5f + reach)
                    line(1 - x, 0.5f - reach, 1 - x, 0.5f + reach)
                }
            }
        }
    }
}
