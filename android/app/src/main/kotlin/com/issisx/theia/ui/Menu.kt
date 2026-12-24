package com.issisx.theia.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp

private val Pad = 6.dp

/** Five rows of controls: what the tabs with the vibration button take, and every setting of a page. */
internal val WideMenuHeight = Cell * 5 + Gap * 4 + Pad * 2

/**
 * Everything that is not in the strip, on four pages. The tabs stay put by the thumb as pages change:
 * in a column over the menu button in the [wide] layout, else in a row at the bottom. A [tall] menu takes
 * all the height it is offered, however little a page holds.
 */
@Composable
internal fun Menu(screen: Screen, wide: Boolean, modifier: Modifier = Modifier, tall: Boolean = false) {
    if (wide) {
        Row(modifier.panel().blockTouches().padding(Pad), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Page(screen, wide = true, Modifier.weight(1f).fillMaxHeight())
            Column(Modifier.width(64.dp.forWords), verticalArrangement = Arrangement.spacedBy(Gap)) {
                Tabs(screen, Modifier.fillMaxWidth())
            }
        }
    } else {
        Column(modifier.panel().blockTouches().padding(Pad), verticalArrangement = Arrangement.spacedBy(Pad)) {
            Page(screen, wide = false, Modifier.weight(1f, fill = tall))
            Hairline()
            Row(horizontalArrangement = Arrangement.spacedBy(Gap)) { Tabs(screen, Modifier.weight(1f)) }
        }
    }
}

@Composable
private fun Page(screen: Screen, wide: Boolean, modifier: Modifier) {
    val tab = screen.memory.tab
    Column(
        modifier.verticalScroll(screen.memory.scrolls[tab.ordinal]),
        verticalArrangement = Arrangement.spacedBy(Gap),
    ) {
        when (tab) {
            Tab.SETUP -> SetupPage(screen, wide)
            Tab.LOOK -> LookPage(screen)
            Tab.DATA -> DataPage(screen, wide)
            Tab.RUNS -> RunsPage(screen, wide)
        }
    }
}

/** The pages, and vibration, so that whoever wants the phone to stop shaking finds it on each of them. */
@Composable
private fun Tabs(screen: Screen, each: Modifier) {
    val memory = screen.memory
    for (tab in Tab.values()) Chip(tab.title, tab == memory.tab, { memory.tab = tab }, each)
    val on = screen.state.haptics
    IconButton(
        if (on) Glyph.VIBRATION else Glyph.STILL, if (on) "Turn vibration off" else "Turn vibration on",
        { screen.actions.setHaptics(!on) }, each, outlined = false, height = Cell, tint = if (on) null else Ink.soft, fill = true,
    )
}
