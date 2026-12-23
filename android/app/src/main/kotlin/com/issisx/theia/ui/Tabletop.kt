package com.issisx.theia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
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
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.layout.layout
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Covered
import com.issisx.theia.model.Posture
import com.issisx.theia.model.RunMode
import kotlinx.coroutines.launch

/** Half folded on a table: the picture stands above the hinge, every control lies below it. */
@Composable
internal fun TabletopLayout(screen: Screen, posture: Posture.Tabletop) {
    val state = screen.state
    val t = state.telemetry
    val memory = screen.memory
    val staged = t.mode == RunMode.STAGED
    val direction = LocalLayoutDirection.current
    val start = screen.safeArea.calculateStartPadding(direction) + 8.dp
    val end = screen.safeArea.calculateEndPadding(direction) + 8.dp
    val scope = rememberCoroutineScope()
    var corner by remember { mutableStateOf(IntOffset.Zero) }

    Box(Modifier.fillMaxSize()) {
        if (memory.stripHidden) {
            LaunchedEffect(Unit) { corner = IntOffset.Zero }
        } else {
            Column(
                Modifier.padding(start = start, top = screen.safeArea.calculateTopPadding() + 4.dp).onCorner { corner = it },
                verticalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                Legend(screen.legend(state.viewMode))
                WarmLine(t.duty)
                FileLine(state)
            }
        }

        Row(
            Modifier
                .offset { IntOffset(0, posture.hingeBottom) }
                .fillMaxWidth()
                .fillMaxHeightBelow(posture.hingeBottom)
                .background(Ink.black)
                .blockTouches()
                .padding(start = start, end = end, top = 6.dp, bottom = screen.safeArea.calculateBottomPadding() + 4.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Column(
                Modifier.weight(1f).fillMaxHeight().verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                Row(
                    Modifier.fillMaxWidth().height(StripHeight).panel().padding(horizontal = 2.dp),
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    PlayButton(screen, 96.dp)
                    if (staged) Approach(screen, short = false, Modifier.weight(1f)) else Spacer(Modifier.weight(1f))
                    val reached = if (t.mode == RunMode.RUNNING) reachedPace(t.rate, t.speed) else null
                    if (reached != null) Txt(reachedText(reached), size = 14.sp, color = reachedColor(t.speed), weight = FontWeight.Medium)
                    if (t.mode == RunMode.REPLAY) ReplayExits(screen)
                    CountButton(screen) {
                        // The slider comes first in the setup beside it.
                        memory.tab = Tab.SETUP
                        scope.launch { memory.scrolls[Tab.SETUP.ordinal].animateScrollTo(0) }
                    }
                }
                Timeline(screen)
                PaceControl(screen)
                if (staged && state.aiming) AimBar(screen)
                if (t.mode == RunMode.RUNNING || t.mode == RunMode.PAUSED) Conservation(t.energyDriftPct, t.angularMomentumDriftPct)
            }
            Menu(screen, Modifier.weight(1f).fillMaxHeight())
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
