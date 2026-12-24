package com.issisx.theia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.calculateStartPadding
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.layout.layout
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import com.issisx.theia.model.Covered
import com.issisx.theia.model.Posture

/** Half folded on a table: the picture stands above the hinge. Below it, what matters most is on the left, the rest beside it. */
@Composable
internal fun TabletopLayout(screen: Screen, posture: Posture.Tabletop) {
    val direction = LocalLayoutDirection.current
    val start = screen.safeArea.calculateStartPadding(direction) + 14.dp
    val end = screen.safeArea.calculateEndPadding(direction) + 4.dp
    var corner by remember { mutableStateOf(IntOffset.Zero) }
    // Nothing is in the way here.
    LaunchedEffect(Unit) { screen.memory.unfold() }

    Box(Modifier.fillMaxSize()) {
        Notes(screen, 1f, Modifier.padding(start = start, top = screen.safeArea.calculateTopPadding() + 4.dp)) { corner = it }
        Row(
            Modifier
                .offset { IntOffset(0, posture.hingeBottom) }
                .fillMaxWidth()
                .fillMaxHeightBelow(posture.hingeBottom)
                .background(Ink.black)
                .blockTouches()
                .padding(start = start, end = end, top = 8.dp, bottom = screen.safeArea.calculateBottomPadding() + 4.dp),
            horizontalArrangement = Arrangement.spacedBy(20.dp),
        ) {
            Column(Modifier.weight(1f).fillMaxHeight(), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Column(
                    Modifier.weight(1f).verticalScroll(rememberScrollState()),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) { HomeTop(screen) }
                PlayRow(screen)
            }
            Column(
                Modifier.weight(1.1f).fillMaxHeight().verticalScroll(screen.memory.scrolls[screen.memory.page.ordinal]),
                verticalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                if (screen.memory.page == Page.HOME) HomeLines(screen) else PageBody(screen)
            }
            Nav(screen)
        }
    }
    ReportCovered(screen.actions, Covered(cornerRight = corner.x, cornerBottom = corner.y))
}

/** Fills from [top] pixels down to the bottom of the window. */
private fun Modifier.fillMaxHeightBelow(top: Int): Modifier = layout { measurable, constraints ->
    val height = (constraints.maxHeight - top).coerceAtLeast(0)
    val placeable = measurable.measure(constraints.copy(minHeight = height, maxHeight = height))
    layout(placeable.width, height) { placeable.place(0, 0) }
}
