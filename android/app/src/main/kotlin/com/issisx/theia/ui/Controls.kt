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
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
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
internal val Touch = 44.dp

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
    height: Dp = Touch,
    size: TextUnit = 13.sp,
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

/** A button that only acts on a second press, for things that cannot be undone. */
@Composable
internal fun ConfirmButton(label: String, onConfirm: () -> Unit, modifier: Modifier = Modifier) {
    var armed by remember { mutableStateOf(false) }
    LaunchedEffect(armed) {
        if (armed) {
            delay(3000)
            armed = false
        }
    }
    Button(
        if (armed) "Tap again" else label,
        {
            if (armed) onConfirm()
            armed = !armed
        },
        modifier,
        kind = if (armed) ButtonKind.DANGER else ButtonKind.NORMAL,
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
    size: TextUnit = 13.sp,
    height: Dp = Touch,
    role: Role = Role.Tab,
    fill: Color = Ink.panel,
    inner: Dp = 4.dp,
) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Box(
        modifier
            .height(height)
            .clip(Corner)
            .background(if (pressed || selected) Ink.raised else fill, Corner)
            .border(1.dp, if (selected) Ink.amber else Ink.line, Corner)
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
internal fun FitGrid(columns: Int, modifier: Modifier = Modifier, gap: Dp = 4.dp, content: @Composable () -> Unit) {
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
    gap: Dp = 4.dp,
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

/** An on/off switch with its label; the whole row toggles. */
@Composable
internal fun Switch(label: String, on: Boolean, onToggle: (Boolean) -> Unit, modifier: Modifier = Modifier, note: String? = null) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Row(
        modifier
            .fillMaxWidth()
            .clip(Corner)
            .background(if (pressed) Ink.raised else Color.Transparent)
            .semantics { stateDescription = if (on) "On" else "Off" }
            .press(interaction, role = Role.Switch) { onToggle(!on) }
            .padding(vertical = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f).padding(end = 8.dp)) {
            Txt(label, size = 13.sp, weight = FontWeight.Medium)
            if (note != null) Txt(note, size = 11.sp, color = Ink.soft)
        }
        Canvas(Modifier.size(40.dp, 36.dp)) {
            val h = 22.dp.toPx()
            val top = (size.height - h) / 2
            val radius = CornerRadius(h / 2)
            drawRoundRect(if (on) Ink.amber else Ink.raised, Offset(0f, top), Size(size.width, h), radius)
            if (!on) drawRoundRect(Ink.faint, Offset(0f, top), Size(size.width, h), radius, style = Stroke(1.dp.toPx()))
            drawCircle(
                if (on) Ink.black else Ink.soft,
                radius = 7.dp.toPx(),
                center = Offset(if (on) size.width - h / 2 else h / 2, size.height / 2),
            )
        }
    }
}

/**
 * A horizontal slider over 0..1. Taps and sideways drags set it; vertical drags are left
 * to the scrolling panel around it.
 */
@Composable
internal fun Slider(
    fraction: Float,
    description: String,
    valueText: String,
    onChange: (Float) -> Unit,
    modifier: Modifier = Modifier,
    onRelease: () -> Unit = {},
    muted: Boolean = false,
    /** Marks this many evenly spaced choices. */
    stops: Int = 0,
) {
    val change by rememberUpdatedState(onChange)
    val release by rememberUpdatedState(onRelease)
    val inset = 10.dp
    Canvas(
        modifier
            .height(Touch)
            .semantics {
                contentDescription = description
                stateDescription = valueText
                progressBarRangeInfo = ProgressBarRangeInfo(fraction, 0f..1f)
                setProgress {
                    change(it.coerceIn(0f, 1f))
                    release()
                    true
                }
            }
            .pointerInput(Unit) {
                detectTapGestures { at ->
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
        val pad = inset.toPx()
        val y = size.height / 2
        val x = pad + (size.width - 2 * pad) * fraction.coerceIn(0f, 1f)
        val thick = 4.dp.toPx()
        drawLine(Ink.edge, Offset(pad, y), Offset(size.width - pad, y), thick, StrokeCap.Round)
        drawLine(if (muted) Ink.faint else Ink.amber, Offset(pad, y), Offset(x, y), thick, StrokeCap.Round)
        for (i in 0 until stops) {
            val at = pad + (size.width - 2 * pad) * i / (stops - 1)
            drawCircle(if (at <= x) Ink.amber else Ink.edge, 4.dp.toPx(), Offset(at, y))
        }
        drawCircle(if (muted) Ink.soft else Ink.amber, 9.dp.toPx(), Offset(x, y))
        drawCircle(Ink.black, 3.dp.toPx(), Offset(x, y))
    }
}

/** A slider in one row: its name and value on the left, and [ends] such as steppers around the track. */
@Composable
internal fun LabeledSlider(
    label: String,
    value: String,
    description: String,
    fraction: Float,
    onChange: (Float) -> Unit,
    modifier: Modifier = Modifier,
    onRelease: () -> Unit = {},
    muted: Boolean = false,
    stops: Int = 0,
    before: @Composable () -> Unit = {},
    after: @Composable () -> Unit = {},
) {
    Row(modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.width(76.dp)) {
            Txt(label, size = 11.sp, color = Ink.soft, maxLines = 1)
            Txt(value, size = 14.sp, weight = FontWeight.Medium, maxLines = 1)
        }
        before()
        Slider(fraction, description, value, onChange, Modifier.weight(1f), onRelease, muted, stops)
        after()
    }
}

/** A small heading above a group of controls. */
@Composable
internal fun Heading(text: String, modifier: Modifier = Modifier, trailing: String? = null) {
    Row(modifier.fillMaxWidth().padding(top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        Txt(text, size = 12.sp, color = Ink.soft, weight = FontWeight.SemiBold, modifier = Modifier.weight(1f))
        if (trailing != null) Txt(trailing, size = 11.sp, color = Ink.soft, maxLines = 1)
    }
}

@Composable
internal fun Hairline(modifier: Modifier = Modifier) {
    Box(modifier.fillMaxWidth().height(1.dp).background(Ink.line))
}

// Symbols, drawn so they do not depend on what the fonts contain.

internal enum class Glyph {
    PLAY, PAUSE, BACKWARD, MINUS, PLUS, DICE, CLOSE, PENCIL, TRASH, MENU, VIBRATION, STILL,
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
        Glyph.PENCIL -> {
            line(0.2f, 0.8f, 0.78f, 0.22f)
            line(0.12f, 0.9f, 0.2f, 0.8f)
        }
        Glyph.TRASH -> {
            line(0.1f, 0.22f, 0.9f, 0.22f)
            line(0.38f, 0.08f, 0.62f, 0.08f)
            line(0.22f, 0.24f, 0.28f, 0.92f)
            line(0.28f, 0.92f, 0.72f, 0.92f)
            line(0.72f, 0.92f, 0.78f, 0.24f)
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
