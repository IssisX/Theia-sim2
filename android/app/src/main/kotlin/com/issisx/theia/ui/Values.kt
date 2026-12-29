package com.issisx.theia.ui

import androidx.compose.foundation.ExperimentalFoundationApi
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
import androidx.compose.foundation.relocation.BringIntoViewRequester
import androidx.compose.foundation.relocation.bringIntoViewRequester
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.TransformOrigin
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.layout.layout
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.math.min

// Every page is ranked the same way: one value far larger than the rest, a few of medium size, and lines for all else.

/** Size of the one value a page is about, of the next ones, and of those after them. */
internal val First = 58.dp
internal val Second = 32.dp
internal val Third = 24.dp

/** Text this large has to fit its place rather than grow with Android's text size. */
private val Dp.asText: TextUnit
    @Composable get() = with(LocalDensity.current) { toSp() }

/** What is too wide for its place is drawn as much smaller as it takes. Its height stays, so nothing below it moves meanwhile. */
private fun Modifier.toFit() = layout { text, place ->
    val whole = text.measure(Constraints())
    val scale = min(1f, place.maxWidth / whole.width.coerceAtLeast(1).toFloat())
    layout((whole.width * scale).toInt(), whole.height) {
        whole.placeWithLayer(0, 0) {
            scaleX = scale
            scaleY = scale
            transformOrigin = TransformOrigin(0f, 0.5f)
        }
    }
}

/** [control], if there is one yet, under [words], or beside them where height is short and they leave it [least] there. */
@Composable
internal fun Controlled(screen: Screen, width: Dp, gap: Dp = 0.dp, least: Dp = 72.dp, words: @Composable () -> Unit, control: @Composable () -> Unit) {
    val taken = width.forWords + gap
    Layout(listOf(words, control), Modifier.fillMaxWidth()) { (said, set), place ->
        val rest = place.maxWidth - taken.roundToPx()
        val beside = screen.low && rest >= least.roundToPx()
        val a = said.first().measure(Constraints.fixedWidth(if (beside) (taken - gap).roundToPx() else place.maxWidth))
        val b = set.firstOrNull()?.measure(Constraints.fixedWidth(if (beside) rest else place.maxWidth))
        val under = b?.height ?: 0
        val high = if (beside) maxOf(a.height, under) else a.height + under
        layout(place.maxWidth, high) {
            a.placeRelative(0, if (beside) (high - a.height) / 2 else 0)
            b?.placeRelative(place.maxWidth - b.width, if (beside) (high - under) / 2 else a.height)
        }
    }
}

/** A value set large, with what it is over it, more about it beside it, and its control under it. */
@Composable
internal fun Big(
    screen: Screen,
    label: String,
    value: String,
    size: Dp,
    color: Color = Ink.text,
    note: String? = null,
    noteColor: Color = Ink.soft,
    least: Dp = 72.dp,
    control: (@Composable (Modifier) -> Unit)? = null,
) {
    // Where height is short, the largest value gives way a little.
    val shown = if (screen.low && size > Second) size * 0.8f else size
    val text = @Composable {
        Column(Modifier.fillMaxWidth()) {
            Txt(label, size = 12.sp, color = Ink.soft, weight = FontWeight.Medium, maxLines = 1, shadow = true)
            Txt(
                value, Modifier.toFit(), size = shown.asText, color = color, weight = FontWeight.SemiBold, maxLines = 1, shadow = true,
                line = (shown * 1.1f).asText,
            )
            if (note != null) Txt(note, size = 12.sp, color = noteColor, maxLines = 1, shadow = true)
        }
    }
    if (control == null) text() else Controlled(screen, 116.dp, least = least, words = text) { control(Modifier.fillMaxWidth()) }
}

/**
 * A small value in a line of its own. With [onClick] it opens, which the arrow says, or just does something if not [opens].
 * What it is called keeps its room, and a value too long for the rest takes more lines.
 */
@Composable
internal fun Line(
    label: String,
    value: String,
    modifier: Modifier = Modifier,
    color: Color = Ink.text,
    open: Boolean = false,
    opens: Boolean = true,
    onClick: (() -> Unit)? = null,
) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val acts = onClick != null && !opens
    Row(
        modifier
            .fillMaxWidth()
            .heightIn(min = LineHeight)
            .clip(Corner)
            .background(if (acts) Ink.field(pressed) else if (pressed) Ink.raised else Color.Transparent)
            .then(
                if (onClick == null) Modifier
                else Modifier.semantics(mergeDescendants = true) {
                    selected = open
                    contentDescription = if (opens) label else "$label $value"
                    if (opens) stateDescription = value + if (open) ", open" else ", closed"
                }.press(interaction, onClick = onClick),
            )
            .padding(horizontal = if (acts) 8.dp else 0.dp, vertical = 3.dp),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Txt(label, Modifier.padding(end = 4.dp), size = 13.sp, color = if (open) Ink.text else Ink.soft, maxLines = 1, shadow = true)
        val room = Modifier.weight(1f, fill = false)
        val tint = if (open) Ink.amber else color
        if (onClick != null && opens) {
            // On a field of its own, or nobody sees that there is something to press.
            Row(
                room.heightIn(min = 24.dp).background(if (open) Ink.picked else Ink.raised, Corner).padding(horizontal = 5.dp, vertical = 2.dp),
                horizontalArrangement = Arrangement.spacedBy(4.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Txt(value, Modifier.weight(1f, fill = false), size = 13.sp, color = tint, weight = FontWeight.Medium, shadow = true)
                Icon(if (open) Glyph.UP else Glyph.DOWN, Ink.amber, 8.dp)
            }
        } else Txt(value, room, size = 13.sp, color = tint, weight = FontWeight.Medium, align = TextAlign.End, shadow = true)
    }
}

internal val LineHeight = 30.dp

/** A [Line] of the crash that opens [more] right below it. */
internal class Opening(val item: Item, val label: String, val value: String, val more: @Composable () -> Unit)

/** Lines in one column, or in two where there is more width than height. */
@Composable
internal fun Lines(screen: Screen, lines: List<Opening>) {
    val memory = screen.memory
    ItemGrid(
        lines, if (screen.low) 2 else 1, lines.firstOrNull { it.item == memory.item }, fill = true,
        cell = { line -> Line(line.label, line.value, open = memory.item == line.item) { memory.toggle(line.item) } },
        more = { line -> InSight(Modifier.padding(bottom = 6.dp)) { line.more() } },
    )
}

/** Something that has just opened. At the lower end of the page it, or what it grows by later, would be out of sight. */
@OptIn(ExperimentalFoundationApi::class)
@Composable
internal fun InSight(modifier: Modifier = Modifier, content: @Composable () -> Unit) {
    val sight = remember { BringIntoViewRequester() }
    var shown by remember { mutableStateOf(IntSize.Zero) }
    val under = with(LocalDensity.current) { FadeHeight.toPx() }
    LaunchedEffect(shown) {
        if (shown != IntSize.Zero) sight.bringIntoView(Rect(0f, 0f, shown.width.toFloat(), shown.height + under))
    }
    Box(modifier.onSizeChanged { shown = it }.bringIntoViewRequester(sight)) { content() }
}

/** Values that are only there to be read, laid out like [Lines]. */
@Composable
internal fun Facts(screen: Screen, stats: List<Stat>) =
    ItemGrid<Stat>(stats, if (screen.low) 2 else 1, null, cell = { stat -> Line(stat.label, stat.value, color = stat.color) }, more = {})

@Composable
private fun <T> ItemGrid(items: List<T>, columns: Int, open: T?, fill: Boolean = false, cell: @Composable (T) -> Unit, more: @Composable (T) -> Unit) =
    OpeningList(items, columns, open, gap = if (columns > 1) 14.dp else 0.dp, fill = fill, cell = cell, more = more)
