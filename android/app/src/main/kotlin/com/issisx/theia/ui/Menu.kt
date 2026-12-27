package com.issisx.theia.ui

import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.animateScrollBy
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.CompositingStrategy
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.layout.boundsInRoot
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.math.roundToInt
import kotlinx.coroutines.launch

/** The open page, largest things first. What does not fit is the least important and scrolls. */
@Composable
internal fun PageColumn(screen: Screen, modifier: Modifier = Modifier) {
    val page = screen.memory.page
    Scrolling(screen.memory.scrolls[page.ordinal], modifier) { if (page == Page.HOME) HomePage(screen) else PageBody(screen) }
}

/** A column that scrolls where it has to, and says so: what goes on below its lower end fades out there, under a button. */
@Composable
internal fun Scrolling(scroll: ScrollState, modifier: Modifier = Modifier, gap: Dp = 8.dp, content: @Composable ColumnScope.() -> Unit) {
    val density = LocalDensity.current
    val more by remember(scroll, density) { derivedStateOf { scroll.maxValue - scroll.value > with(density) { 8.dp.toPx() } } }
    val scope = rememberCoroutineScope()
    var height by remember { mutableIntStateOf(0) }
    Box(modifier.fillMaxWidth().onSizeChanged { height = it.height }) {
        Column(
            Modifier.fillMaxWidth().then(if (more) FadesOut else Modifier).verticalScroll(scroll),
            verticalArrangement = Arrangement.spacedBy(gap),
            content = content,
        )
        if (more) More(Modifier.align(Alignment.BottomCenter)) { scope.launch { scroll.animateScrollBy(height * 0.8f) } }
    }
}

/** The end of a page that goes on, where nothing can be read well. */
internal val FadeHeight = 44.dp

private val FadesOut = Modifier
    .graphicsLayer { compositingStrategy = CompositingStrategy.Offscreen }
    .drawWithContent {
        drawContent()
        val end = FadeHeight.toPx()
        drawRect(
            Brush.verticalGradient(listOf(Color.Black, Color.Transparent), startY = size.height - end, endY = size.height),
            topLeft = Offset(0f, size.height - end), size = Size(size.width, end), blendMode = BlendMode.DstIn,
        )
    }

@Composable
private fun More(modifier: Modifier, onClick: () -> Unit) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Row(
        modifier
            .height(26.dp)
            .clip(CircleShape)
            .background(if (pressed) Ink.edge else Ink.picked)
            .semantics(mergeDescendants = true) { contentDescription = "More below" }
            .press(interaction, onClick = onClick)
            .padding(horizontal = 12.dp),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Txt("More", size = 12.sp, weight = FontWeight.SemiBold, maxLines = 1)
        Icon(Glyph.DOWN, Ink.amber, 10.dp)
    }
}

/** One of the pages about the crash, under its name. */
@Composable
internal fun PageBody(screen: Screen) {
    PageTitle(screen)
    when (screen.memory.page) {
        Page.HOME -> {}
        Page.LOOK -> LookPage(screen)
        Page.DATA -> DataPage(screen)
        Page.RUNS -> RunsPage(screen)
    }
}

@Composable
private fun PageTitle(screen: Screen) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Txt(screen.memory.page.title, Modifier.weight(1f), size = 18.sp, weight = FontWeight.SemiBold, shadow = true)
        IconButton(Glyph.CLOSE, "Close page", { screen.memory.open(Page.HOME) }, outlined = false, height = Cell, tint = Ink.soft)
    }
}

/**
 * The other pages, quiet at the edge of the picture. A tap opens one, a tap on the open one goes back. [onCorner] gets
 * the lower left corner of the names, in pixels of the picture.
 */
@Composable
internal fun Nav(screen: Screen, modifier: Modifier = Modifier, onCorner: (IntOffset) -> Unit = {}) {
    Column(modifier, verticalArrangement = Arrangement.spacedBy(4.dp), horizontalAlignment = Alignment.End) {
        for (page in Page.values()) {
            NavItem(
                screen, page,
                Modifier.onGloballyPositioned {
                    val bounds = it.boundsInRoot()
                    if (page == Page.RUNS) onCorner(IntOffset(bounds.left.roundToInt(), bounds.bottom.roundToInt()))
                },
            )
        }
    }
}

private val Page.icon: Glyph
    get() = when (this) {
        Page.HOME -> Glyph.SETUP
        Page.LOOK -> Glyph.LOOK
        Page.DATA -> Glyph.DATA
        Page.RUNS -> Glyph.RUNS
    }

internal val NavWidth = 56.dp

@Composable
private fun NavItem(screen: Screen, page: Page, modifier: Modifier) {
    val open = screen.memory.page == page
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val color = if (open) Ink.amber else Ink.soft
    Column(
        modifier
            .width(NavWidth.forWords)
            .height(48.dp)
            .clip(Corner)
            .background(if (open) Ink.picked else if (pressed) Ink.line else Ink.raised.copy(alpha = 0.8f))
            .semantics(mergeDescendants = true) {
                selected = open
                if (open && page != Page.HOME) contentDescription = "Close ${page.title}"
            }
            .press(interaction, role = Role.Tab) { if (!open || page != Page.HOME) screen.memory.open(page) },
        verticalArrangement = Arrangement.spacedBy(3.dp, Alignment.CenterVertically),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Icon(page.icon, color, 17.dp)
        Txt(page.title, size = 12.sp, color = color, weight = if (open) FontWeight.SemiBold else FontWeight.Medium, maxLines = 1, shadow = true)
    }
}
