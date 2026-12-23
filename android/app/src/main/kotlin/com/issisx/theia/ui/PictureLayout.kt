package com.issisx.theia.ui

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.calculateStartPadding
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.max
import androidx.compose.ui.unit.min
import com.issisx.theia.model.Covered
import com.issisx.theia.model.RunMode

private val Edge = 6.dp

/**
 * The picture fills the window with one thin strip at the bottom. The menu opens from there: at the side
 * where there is width for it, as a low sheet in the [narrow] layout. A tap on the picture closes it, and
 * with nothing open hides the strip as well.
 */
@Composable
internal fun PictureLayout(screen: Screen, narrow: Boolean) {
    val memory = screen.memory
    if (memory.stripHidden) {
        ReportCovered(screen.actions, Covered())
        return
    }
    val state = screen.state
    val density = LocalDensity.current
    val direction = LocalLayoutDirection.current
    val start = max(screen.safeArea.calculateStartPadding(direction), Edge)
    val end = max(screen.safeArea.calculateEndPadding(direction), Edge)
    val top = screen.safeArea.calculateTopPadding()
    val bottom = max(screen.safeArea.calculateBottomPadding(), Edge)
    val menu = memory.panel == Panel.MENU
    val aiming = state.aiming && state.telemetry.mode == RunMode.STAGED && memory.panel == Panel.NONE

    var sheetPx by remember { mutableIntStateOf(0) }
    var aimPx by remember { mutableIntStateOf(0) }
    var corner by remember { mutableStateOf(IntOffset.Zero) }

    BoxWithConstraints(Modifier.fillMaxSize()) {
        val menuWidth = min(300.dp, maxWidth / 2)
        val above = maxHeight - top - bottom - StripHeight - Edge
        val menuHeight = if (narrow) min(maxHeight * 0.45f - StripHeight, above) else above
        // The narrow strip carries its timeline on top; panels take its place.
        val line = narrow && state.telemetry.run { mode != RunMode.STAGED && endHours > 0 } && memory.panel == Panel.NONE

        Column(
            Modifier.padding(start = start + 4.dp, top = top + 4.dp).onCorner { corner = it },
            verticalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            Legend(screen.legend(state.viewMode))
            WarmLine(state.telemetry.duty)
            FileLine(state)
        }

        Column(
            Modifier.align(Alignment.BottomCenter).fillMaxWidth().padding(start = start, end = end, bottom = bottom),
            verticalArrangement = Arrangement.spacedBy(Edge),
            horizontalAlignment = Alignment.End,
        ) {
            when (memory.panel) {
                Panel.MENU -> Menu(
                    screen,
                    (if (narrow) Modifier.fillMaxWidth() else Modifier.width(menuWidth))
                        .heightIn(max = menuHeight)
                        .onSizeChanged { sheetPx = it.height },
                )
                Panel.PACE -> PaceControl(screen, popover)
                Panel.PARTICLES -> ParticleControl(screen, popover)
                Panel.NONE -> if (aiming) AimBar(screen, Modifier.onSizeChanged { aimPx = it.height })
            }
            Strip(screen, narrow, line, Modifier.fillMaxWidth())
        }

        // The small sliders are left out: the scene should not move while one is being set.
        val covered = with(density) {
            val strip = (bottom + StripHeight + if (line) TimelineLine else 0.dp).roundToPx()
            Covered(
                right = if (menu && !narrow) (menuWidth + end).roundToPx() else 0,
                bottom = strip + if (menu && narrow) sheetPx else if (aiming) aimPx else 0,
                cornerRight = corner.x,
                cornerBottom = corner.y,
            )
        }
        ReportCovered(screen.actions, covered)
    }
}

private val popover = Modifier.widthIn(max = 460.dp).panel().blockTouches().padding(horizontal = 8.dp, vertical = 2.dp)
