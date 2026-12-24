package com.issisx.theia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.boundsInRoot
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.math.roundToInt

/** The open page, largest things first. What does not fit is the least important and scrolls. */
@Composable
internal fun PageColumn(screen: Screen, modifier: Modifier = Modifier) {
    val page = screen.memory.page
    Column(
        modifier.fillMaxWidth().verticalScroll(screen.memory.scrolls[page.ordinal]),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        if (page == Page.HOME) HomePage(screen) else PageBody(screen)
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
    Column(modifier, horizontalAlignment = Alignment.End) {
        for (page in listOf(Page.LOOK, Page.DATA, Page.RUNS)) {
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
            .background(if (pressed) Ink.raised else Color.Transparent)
            .semantics(mergeDescendants = true) {
                selected = open
                if (open) contentDescription = "Close ${page.title}"
            }
            .press(interaction, role = Role.Tab) { screen.memory.open(page) },
        verticalArrangement = Arrangement.spacedBy(3.dp, Alignment.CenterVertically),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Icon(page.icon, color, 17.dp)
        Txt(page.title, size = 12.sp, color = color, weight = if (open) FontWeight.SemiBold else FontWeight.Medium, maxLines = 1, shadow = true)
    }
}
