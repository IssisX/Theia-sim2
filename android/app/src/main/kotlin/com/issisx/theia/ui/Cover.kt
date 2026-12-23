package com.issisx.theia.ui

import androidx.compose.animation.core.Animatable
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.Orientation
import androidx.compose.foundation.gestures.draggable
import androidx.compose.foundation.gestures.rememberDraggableState
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.calculateStartPadding
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.layout.layout
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Covered
import com.issisx.theia.model.RunMode
import kotlinx.coroutines.launch
import kotlin.math.roundToInt

private val SheetShape = RoundedCornerShape(topStart = 12.dp, topEnd = 12.dp)

/** The cover screen: the picture fills it, with tabs on top and a sheet that slides up from below. */
@Composable
internal fun CoverLayout(screen: Screen) {
    val state = screen.state
    val memory = screen.memory
    val t = state.telemetry
    val density = LocalDensity.current
    val direction = LocalLayoutDirection.current
    val start = screen.safeArea.calculateStartPadding(direction)
    val end = screen.safeArea.calculateEndPadding(direction)
    val aiming = state.aiming && t.mode == RunMode.STAGED

    var topPx by remember { mutableIntStateOf(0) }
    var chromePx by remember { mutableIntStateOf(0) }
    var pillPx by remember { mutableIntStateOf(0) }
    var aimPx by remember { mutableIntStateOf(0) }
    var cameraPx by remember { mutableIntStateOf(0) }
    var corner by remember { mutableStateOf(IntOffset.Zero) }

    BoxWithConstraints(Modifier.fillMaxSize()) {
        val screenPx = constraints.maxHeight
        // Open, the sheet reaches about 60 % of the height.
        val contentPx = maxOf((screenPx * 0.6f).roundToInt() - chromePx, with(density) { 200.dp.roundToPx() })
        val progress = remember { Animatable(if (memory.sheetOpen) 1f else 0f) }
        LaunchedEffect(memory.sheetOpen) { progress.animateTo(if (memory.sheetOpen) 1f else 0f) }

        Column(
            Modifier.fillMaxWidth().padding(start = start, end = end),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            ViewTabs(
                state.viewMode, screen.actions,
                Modifier
                    .onSizeChanged { topPx = it.height }
                    .padding(top = screen.safeArea.calculateTopPadding() + 4.dp, start = 8.dp, end = 8.dp),
            )
            if (aiming && !memory.sheetOpen) {
                Column(
                    Modifier
                        .onSizeChanged { aimPx = it.height }
                        .padding(horizontal = 8.dp)
                        .panel()
                        .blockTouches()
                        .padding(8.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    AimChoices(state.aimTool, state.aimPlane, screen.actions)
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Txt(
                            aimInstruction(state.aimTool, state.aimPlane),
                            Modifier.weight(1f).padding(end = 8.dp), size = 12.sp, color = Ink.soft,
                        )
                        Button("Done", { screen.actions.setAiming(false) }, Modifier.width(72.dp))
                    }
                }
            } else if (!memory.sheetOpen) {
                Legend(screen.legend(state.viewMode), Modifier.padding(start = 8.dp).onCorner { corner = it }.width(200.dp))
            }
        }

        Column(Modifier.align(Alignment.BottomCenter).fillMaxWidth()) {
            Box(Modifier.fillMaxWidth()) {
                Column(Modifier.align(Alignment.BottomStart).padding(start = start + 8.dp, end = end + 8.dp)) {
                    if (!memory.sheetOpen) {
                        // Within reach of the right thumb, above the readings.
                        // Two columns in a short window, such as split screen.
                        val room = screenPx - topPx - chromePx - pillPx
                        CameraColumn(
                            state.camera, screen.actions,
                            Modifier.align(Alignment.End).padding(bottom = 6.dp).onSizeChanged { cameraPx = it.width },
                            columns = if (room < with(density) { 340.dp.roundToPx() }) 2 else 1,
                        )
                    }
                    Pill(
                        screen,
                        Modifier.onSizeChanged { pillPx = it.height }.padding(bottom = 6.dp),
                    )
                }
            }
            Dock(screen, progress, contentPx, start.value, end.value) { chromePx = it }
        }
        val covered = with(density) {
            if (memory.sheetOpen) {
                Covered(top = topPx, bottom = pillPx + chromePx + contentPx)
            } else {
                Covered(
                    top = topPx + if (aiming) aimPx + 6.dp.roundToPx() else 0,
                    right = cameraPx + (end + 8.dp).roundToPx(),
                    bottom = pillPx + chromePx,
                    cornerRight = if (aiming) 0 else corner.x,
                    cornerBottom = if (aiming) 0 else corner.y,
                )
            }
        }
        ReportCovered(screen.actions, covered)
    }
}

/** The few numbers that must always be in view. Tapping opens the full data. */
@Composable
private fun Pill(screen: Screen, modifier: Modifier) {
    val t = screen.state.telemetry
    val memory = screen.memory
    val interaction = remember { MutableInteractionSource() }
    Row(
        modifier
            .fillMaxWidth()
            .panel()
            .press(interaction) {
                memory.tab = Tab.DATA
                memory.sheetOpen = true
            }
            .padding(horizontal = 10.dp, vertical = 6.dp),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        @Composable
        fun cell(label: String, value: String, weight: Float, bad: Boolean = false) {
            Column(Modifier.weight(weight)) {
                Txt(label, size = 11.sp, color = Ink.soft, maxLines = 1)
                Txt(value, size = 14.sp, weight = FontWeight.Medium, color = if (bad) Ink.red else Ink.text, maxLines = 1)
            }
        }
        cell("Time", formatHours(t.hours), 0.7f)
        cell("Energy drift", formatDrift(t.energyDriftPct), 1f, driftIsBad(t.energyDriftPct))
        cell("Momentum drift", formatDrift(t.angularMomentumDriftPct), 1.2f, driftIsBad(t.angularMomentumDriftPct))
        cell("Disk, Moons", formatMass(t.diskMassLunar), 0.95f)
    }
}

/**
 * The sheet. Its transport and timeline stay in view; dragging the handle or tapping a
 * tab brings up the panels beneath them.
 */
@Composable
private fun Dock(
    screen: Screen,
    progress: Animatable<Float, *>,
    contentPx: Int,
    startDp: Float,
    endDp: Float,
    onChrome: (Int) -> Unit,
) {
    val memory = screen.memory
    val scope = rememberCoroutineScope()
    val drag = rememberDraggableState { delta ->
        scope.launch { progress.snapTo((progress.value - delta / contentPx).coerceIn(0f, 1f)) }
    }
    val sheetDrag = Modifier.draggable(
        drag,
        Orientation.Vertical,
        onDragStopped = { velocity ->
            val open = if (velocity < -600f) true else if (velocity > 600f) false else progress.value > 0.5f
            memory.sheetOpen = open
            progress.animateTo(if (open) 1f else 0f)
        },
    )
    var headPx by remember { mutableIntStateOf(0) }
    var tabsPx by remember { mutableIntStateOf(0) }
    var footPx by remember { mutableIntStateOf(0) }
    LaunchedEffect(headPx, tabsPx, footPx) { onChrome(headPx + tabsPx + footPx) }
    val showContent by remember { derivedStateOf { memory.sheetOpen || progress.value > 0f } }
    val sides = Modifier.padding(start = startDp.dp + 10.dp, end = endDp.dp + 10.dp)

    Column(
        Modifier
            .fillMaxWidth()
            .background(Ink.panel, SheetShape)
            .border(1.dp, Ink.line, SheetShape)
            .blockTouches(),
    ) {
        Column(Modifier.onSizeChanged { headPx = it.height }) {
            val interaction = remember { MutableInteractionSource() }
            Box(
                Modifier
                    .fillMaxWidth()
                    .height(Touch)
                    .then(sheetDrag)
                    .semantics { contentDescription = if (memory.sheetOpen) "Close panel" else "Open panel" }
                    .press(interaction) { memory.sheetOpen = !memory.sheetOpen }
                    .drawBehind {
                        val w = 36.dp.toPx()
                        val h = 4.dp.toPx()
                        drawRoundRect(Ink.faint, Offset((size.width - w) / 2, (size.height - h) / 2), Size(w, h), CornerRadius(h / 2))
                    },
            )
            Transport(screen, sides)
            RecordedTimeline(screen, sides.padding(top = 6.dp))
        }
        Row(
            sides
                .onSizeChanged { tabsPx = it.height }
                .fillMaxWidth()
                .then(sheetDrag)
                .padding(vertical = 6.dp),
            horizontalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            for (tab in Tab.values()) {
                Chip(
                    tab.title, memory.sheetOpen && memory.tab == tab,
                    {
                        if (memory.sheetOpen && memory.tab == tab) {
                            memory.sheetOpen = false
                        } else {
                            memory.tab = tab
                            memory.sheetOpen = true
                        }
                    },
                    Modifier.weight(1f),
                )
            }
        }
        if (showContent) {
            Box(
                Modifier
                    .fillMaxWidth()
                    .clipToBounds()
                    // Height follows the sheet's position without recomposing what is inside.
                    .layout { measurable, constraints ->
                        val inner = measurable.measure(constraints.copy(minHeight = contentPx, maxHeight = contentPx))
                        layout(inner.width, (contentPx * progress.value).roundToInt()) { inner.place(0, 0) }
                    },
            ) {
                Column {
                    Hairline()
                    Column(
                        Modifier.fillMaxSize().verticalScroll(memory.scrolls[memory.tab.ordinal]).then(sides).padding(top = 8.dp, bottom = 16.dp),
                        verticalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        SheetContent(screen, memory.tab)
                    }
                }
            }
        }
        Spacer(Modifier.onSizeChanged { footPx = it.height }.height(screen.safeArea.calculateBottomPadding()))
    }
}

@Composable
private fun SheetContent(screen: Screen, tab: Tab) {
    val state = screen.state
    val t = state.telemetry
    when (tab) {
        Tab.SETUP -> Settings(screen) { on ->
            // The picture has to be in reach to aim on it.
            if (on) screen.memory.sheetOpen = false
        }
        Tab.VIEW -> {
            Legend(screen.legend(state.viewMode), Modifier.fillMaxWidth())
            ViewPanel(screen, overlayColumns = 3, cameraColumns = 4)
        }
        Tab.DATA -> {
            Conservation(t.energyDriftPct, t.angularMomentumDriftPct, sideBySide = true)
            WarmNote(t.thermalStatus, t.duty)
            Stats(t, 3)
            BodyList(state.bodies, state.trackedId, screen.actions)
        }
        Tab.RUNS -> Runs(screen)
    }
}
