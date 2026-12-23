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
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.layout.layout
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import com.issisx.theia.model.Covered
import com.issisx.theia.model.Posture

/** Half folded on a table: the picture stands above the hinge, every control lies below it. */
@Composable
internal fun TabletopLayout(screen: Screen, posture: Posture.Tabletop) {
    val state = screen.state
    val memory = screen.memory
    val t = state.telemetry
    val density = LocalDensity.current
    val direction = LocalLayoutDirection.current
    val start = screen.safeArea.calculateStartPadding(direction)
    val end = screen.safeArea.calculateEndPadding(direction)
    var topPx by remember { mutableIntStateOf(0) }
    var bottomPx by remember { mutableIntStateOf(0) }
    var corner by remember { mutableStateOf(IntOffset.Zero) }

    Box(Modifier.fillMaxSize()) {
        Box(Modifier.fillMaxWidth().height(with(density) { posture.hingeTop.toDp() }).clipToBounds()) {
            Column(
                Modifier.fillMaxWidth().padding(start = start, end = end),
                verticalArrangement = Arrangement.spacedBy(6.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                ViewTabs(
                    state.viewMode, screen.actions,
                    Modifier
                        .onSizeChanged { topPx = it.height }
                        .padding(top = screen.safeArea.calculateTopPadding() + 4.dp, start = 8.dp, end = 8.dp)
                        .widthIn(max = 460.dp),
                )
                Box(Modifier.fillMaxWidth().padding(start = 8.dp)) {
                    Legend(screen.legend(state.viewMode), Modifier.onCorner { corner = it }.width(200.dp))
                }
            }
            CameraRow(
                state.camera, screen.actions,
                Modifier
                    .align(Alignment.BottomCenter)
                    .onSizeChanged { bottomPx = it.height }
                    .padding(start = start + 8.dp, end = end + 8.dp, bottom = 6.dp)
                    .widthIn(max = 520.dp)
                    .fillMaxWidth(),
            )
        }

        Column(
            Modifier
                .offset { IntOffset(0, posture.hingeBottom) }
                .fillMaxWidth()
                .fillMaxHeightBelow(posture.hingeBottom)
                .background(Ink.black)
                .blockTouches()
                .padding(start = start + 8.dp, end = end + 8.dp, bottom = screen.safeArea.calculateBottomPadding() + 4.dp)
                .padding(top = 6.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            RecordedTimeline(screen, barHeight = 72)
            Transport(screen)
            Row(Modifier.fillMaxWidth().weight(1f), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                Column(Modifier.weight(1f).fillMaxHeight().panel()) {
                    Conservation(t.energyDriftPct, t.angularMomentumDriftPct, Modifier.padding(6.dp), sideBySide = true)
                    Column(
                        Modifier.fillMaxSize().verticalScroll(memory.scrolls[Tab.DATA.ordinal]).padding(8.dp),
                        verticalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        WarmNote(t.thermalStatus, t.duty)
                        Stats(t, 3)
                        BodyList(state.bodies, state.trackedId, screen.actions)
                    }
                }
                Column(Modifier.weight(1f).fillMaxHeight().panel()) {
                    val tab = if (memory.tab == Tab.DATA) Tab.SETUP else memory.tab
                    Row(Modifier.padding(6.dp), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                        for (item in listOf(Tab.SETUP, Tab.VIEW, Tab.RUNS)) {
                            Chip(item.title, item == tab, { memory.tab = item }, Modifier.weight(1f))
                        }
                    }
                    Hairline()
                    Column(
                        Modifier.fillMaxSize().verticalScroll(memory.scrolls[tab.ordinal]).padding(8.dp),
                        verticalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        when (tab) {
                            Tab.VIEW -> ViewPanel(screen, overlayColumns = 3)
                            Tab.RUNS -> Runs(screen)
                            else -> Settings(screen)
                        }
                    }
                }
            }
        }
    }
    ReportCovered(screen.actions, Covered(top = topPx, bottom = bottomPx, cornerRight = corner.x, cornerBottom = corner.y))
}

/** Fills from [top] pixels down to the bottom of the window. */
private fun Modifier.fillMaxHeightBelow(top: Int): Modifier = layout { measurable, constraints ->
    val height = (constraints.maxHeight - top).coerceAtLeast(0)
    val placeable = measurable.measure(constraints.copy(minHeight = height, maxHeight = height))
    layout(placeable.width, height) { placeable.place(0, 0) }
}
