package com.issisx.theia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.calculateStartPadding
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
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
import androidx.compose.ui.draw.clip
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Covered
import com.issisx.theia.model.RunMode

/**
 * The unfolded screen: readings on the left, settings on the right, time along the
 * bottom, and the middle left to the picture.
 */
@Composable
internal fun UnfoldedLayout(screen: Screen) {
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

    BoxWithConstraints(Modifier.fillMaxSize()) {
        val narrow = maxWidth < 800.dp
        // With a large screen zoom both rails would leave no room for the picture.
        val oneRail = maxWidth < 660.dp
        val leftOpen = memory.leftRailOpen && !(oneRail && memory.rightRailOpen)
        val leftWidth = (if (narrow) 180.dp else 200.dp) + start
        val rightWidth = (if (narrow) 224.dp else 240.dp) + end

        Row(Modifier.fillMaxSize()) {
            if (leftOpen) {
                Rail(screen, leftWidth, start, 0.dp) {
                    RailHeader("Telemetry", Glyph.LEFT, "Hide telemetry") { memory.leftRailOpen = false }
                    Conservation(t.energyDriftPct, t.angularMomentumDriftPct, Modifier.padding(start = 8.dp, end = 8.dp, top = 8.dp))
                    Column(
                        Modifier.fillMaxSize().verticalScroll(memory.scrolls[Tab.DATA.ordinal]).padding(8.dp),
                        verticalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        WarmNote(t.thermalStatus, t.duty)
                        Stats(t, 1)
                        BodyList(state.bodies, state.trackedId, screen.actions, columns = 2)
                    }
                }
            }
            Box(Modifier.weight(1f).fillMaxHeight()) {
                Column(
                    Modifier.fillMaxWidth().padding(top = screen.safeArea.calculateTopPadding() + 6.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                ) {
                    // A collapsed rail leaves its handle at the edge, so the tabs move inward.
                    val leftGap = if (leftOpen) 6.dp else 6.dp + Touch + start
                    val rightGap = if (memory.rightRailOpen) 6.dp else 6.dp + Touch + end
                    Row(
                        Modifier
                            .onSizeChanged { topPx = it.height }
                            .padding(start = leftGap, end = rightGap)
                            .widthIn(max = 460.dp),
                        horizontalArrangement = Arrangement.spacedBy(4.dp),
                    ) {
                        ViewTabs(state.viewMode, screen.actions, Modifier.weight(1f))
                        IconButton(
                            Glyph.LAYERS, "Overlays", { memory.overlaysOpen = !memory.overlaysOpen },
                            selected = memory.overlaysOpen,
                        )
                    }
                    Column(
                        Modifier.align(Alignment.Start).padding(start = leftGap).onCorner { corner = it },
                        verticalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        if (memory.overlaysOpen) {
                            Column(Modifier.widthIn(max = 300.dp).panel().blockTouches().padding(8.dp)) {
                                OverlayToggles(state.overlays, screen.actions, 2)
                            }
                        } else {
                            Legend(screen.legend(state.viewMode), Modifier.width(200.dp))
                        }
                        if (!leftOpen) DriftBadge(t.energyDriftPct, t.angularMomentumDriftPct)
                    }
                }
                Column(
                    Modifier
                        .align(Alignment.BottomCenter)
                        .fillMaxWidth()
                        .onSizeChanged { bottomPx = it.height }
                        .padding(horizontal = 4.dp)
                        .padding(bottom = screen.safeArea.calculateBottomPadding() + 6.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    if (state.aiming && t.mode == RunMode.STAGED) {
                        Box(Modifier.fillMaxWidth().panel().padding(8.dp)) {
                            Txt(aimInstruction(state.aimTool, state.aimPlane), size = 12.sp)
                        }
                    }
                    CameraRow(state.camera, screen.actions, Modifier.fillMaxWidth())
                    Column(Modifier.fillMaxWidth().panel().blockTouches().padding(8.dp)) {
                        Transport(screen)
                        RecordedTimeline(screen, Modifier.padding(top = 6.dp))
                    }
                }
            }
            if (memory.rightRailOpen) {
                Rail(screen, rightWidth, 0.dp, end) {
                    val tabs = listOf(Tab.SETUP, Tab.VIEW, Tab.RUNS)
                    // The sheet's Data tab is the left rail here.
                    val tab = if (memory.tab == Tab.DATA) Tab.SETUP else memory.tab
                    Row(Modifier.padding(start = 4.dp, end = 4.dp, top = 4.dp), horizontalArrangement = Arrangement.spacedBy(3.dp)) {
                        IconButton(Glyph.RIGHT, "Hide settings", { memory.rightRailOpen = false }, outlined = false)
                        for (item in tabs) {
                            Chip(item.title, item == tab, { memory.tab = item }, Modifier.weight(1f), size = 12.sp)
                        }
                    }
                    Hairline(Modifier.padding(top = 4.dp))
                    Column(
                        Modifier.fillMaxSize().verticalScroll(memory.scrolls[tab.ordinal]).padding(8.dp),
                        verticalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        when (tab) {
                            Tab.VIEW -> ViewPanel(screen, overlayColumns = 2)
                            Tab.RUNS -> Runs(screen)
                            else -> Settings(screen)
                        }
                    }
                }
            }
        }

        if (!leftOpen) {
            Handle(Glyph.RIGHT, "Show telemetry", Alignment.TopStart, screen, start, 0.dp) {
                memory.leftRailOpen = true
                if (oneRail) memory.rightRailOpen = false
            }
        }
        if (!memory.rightRailOpen) {
            Handle(Glyph.LEFT, "Show settings", Alignment.TopEnd, screen, 0.dp, end) { memory.rightRailOpen = true }
        }

        val covered = with(density) {
            Covered(
                left = if (leftOpen) leftWidth.roundToPx() else 0,
                top = topPx + screen.safeArea.calculateTopPadding().roundToPx(),
                right = if (memory.rightRailOpen) rightWidth.roundToPx() else 0,
                bottom = bottomPx,
                cornerRight = corner.x,
                cornerBottom = corner.y,
            )
        }
        ReportCovered(screen.actions, covered)
    }
}

@Composable
private fun Rail(screen: Screen, width: Dp, start: Dp, end: Dp, content: @Composable () -> Unit) {
    Box(Modifier.width(width).fillMaxHeight().background(Ink.panel).border(1.dp, Ink.line).blockTouches()) {
        Column(
            Modifier.fillMaxSize().padding(
                start = start,
                end = end,
                top = screen.safeArea.calculateTopPadding(),
                bottom = screen.safeArea.calculateBottomPadding(),
            ),
        ) { content() }
    }
}

@Composable
private fun RailHeader(title: String, glyph: Glyph, description: String, onHide: () -> Unit) {
    Row(Modifier.fillMaxWidth().padding(start = 10.dp, end = 4.dp, top = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        Txt(title, Modifier.weight(1f), size = 13.sp, weight = FontWeight.SemiBold)
        IconButton(glyph, description, onHide, outlined = false)
    }
    Hairline(Modifier.padding(top = 4.dp))
}

/** What is left of a collapsed rail. */
@Composable
private fun BoxScope.Handle(
    glyph: Glyph,
    description: String,
    alignment: Alignment,
    screen: Screen,
    start: Dp,
    end: Dp,
    onShow: () -> Unit,
) {
    Box(
        Modifier
            .align(alignment)
            .padding(start = start, end = end, top = screen.safeArea.calculateTopPadding() + 6.dp)
            .clip(Corner)
            .background(Ink.panel),
    ) {
        IconButton(glyph, description, onShow)
    }
}

/** Keeps the conservation numbers in view while the telemetry rail is hidden. */
@Composable
private fun DriftBadge(energyPct: Double, momentumPct: Double) {
    Row(Modifier.panel().padding(horizontal = 10.dp, vertical = 6.dp), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
        for ((label, value) in listOf("Energy drift" to energyPct, "Momentum drift" to momentumPct)) {
            Column(Modifier.width(96.dp)) {
                Txt(label, size = 11.sp, color = Ink.soft, maxLines = 1)
                Txt(formatDrift(value), size = 14.sp, color = if (driftIsBad(value)) Ink.red else Ink.text, maxLines = 1)
            }
        }
    }
}
