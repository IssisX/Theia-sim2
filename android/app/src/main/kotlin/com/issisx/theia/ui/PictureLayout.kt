package com.issisx.theia.ui

import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.calculateEndPadding
import androidx.compose.foundation.layout.calculateStartPadding
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalAccessibilityManager
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.max
import com.issisx.theia.model.Covered
import com.issisx.theia.model.RunMode
import kotlinx.coroutines.delay

private val Edge = 14.dp
private val ColumnWidth = 204.dp

/** How long the controls stay without being touched while something plays. */
private const val STAY_MS = 6000L

/**
 * While a run or a replay plays, whoever watches it wants the picture: after a while without a touch the controls fold down
 * to the clock and the button to pause. They come back with a tap, and on their own when it stops. An open page or line is
 * in use and stays. Returns how much of the controls is to be seen.
 */
@Composable
private fun fold(screen: Screen): Float {
    val memory = screen.memory
    val t = screen.state.telemetry
    val plays = t.mode == RunMode.RUNNING || t.mode == RunMode.REPLAY && t.playing
    val idle = plays && memory.page == Page.HOME && memory.item == null && !memory.hidden && !memory.held
    // Longer, or never, for those who have asked Android for more time.
    val stay = LocalAccessibilityManager.current?.calculateRecommendedTimeoutMillis(STAY_MS, containsControls = true) ?: STAY_MS
    LaunchedEffect(idle, memory.touches, stay) {
        if (!idle) memory.folded = false
        else if (stay < Long.MAX_VALUE) {
            delay(stay)
            memory.folded = true
        }
    }
    return animateFloatAsState(if (memory.folded) 0f else 1f, tween(if (memory.folded) 600 else 150)).value
}

/** Notes every touch before it reaches a control, and when the finger leaves again. */
private fun Modifier.keepsUnfolded(memory: UiMemory) = pointerInput(memory) {
    awaitEachGesture {
        awaitFirstDown(requireUnconsumed = false, pass = PointerEventPass.Initial)
        memory.unfold()
        memory.held = true
        try {
            while (awaitPointerEvent(PointerEventPass.Final).changes.any { it.pressed }) Unit
        } finally {
            memory.held = false
        }
    }
}

/**
 * The open screen: the scene in the wide part on the right, and one column down the left side with everything the
 * page is about, ranked by size, and the button to press next at its foot. A tap on the picture hides all of it.
 * See [fold] for what happens while a run plays.
 */
@Composable
internal fun OpenLayout(screen: Screen) {
    val memory = screen.memory
    val direction = LocalLayoutDirection.current
    val start = max(screen.safeArea.calculateStartPadding(direction), Edge)
    val end = screen.safeArea.calculateEndPadding(direction)
    val top = screen.safeArea.calculateTopPadding() + 4.dp
    val bottom = max(screen.safeArea.calculateBottomPadding(), Edge)
    val width = ColumnWidth.forWords
    val side = start + width + Edge
    var corner by remember { mutableStateOf(IntOffset.Zero) }
    var names by remember { mutableStateOf(IntOffset.Zero) }
    val seen = fold(screen)

    if (memory.folded && !memory.hidden) {
        // In the same places as in the column, so that they seem to stay.
        Column(Modifier.fillMaxHeight().width(side).padding(start = start, end = Edge, top = top, bottom = bottom)) {
            FoldedClock(screen)
            Spacer(Modifier.weight(1f))
            PlayButton(screen)
        }
    }
    if (!memory.hidden && seen > 0f) {
        Column(
            Modifier
                .alpha(seen)
                .fillMaxHeight()
                .width(side)
                .background(sideShade)
                .keepsUnfolded(memory)
                .blockTouches()
                .padding(start = start, end = Edge, top = top, bottom = bottom),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            PageColumn(screen, Modifier.weight(1f))
            PlayRow(screen)
        }
        Nav(screen, Modifier.alpha(seen).fillMaxWidth().padding(top = top, end = end + 4.dp)) { names = it }
    }
    Notes(screen, seen, Modifier.padding(start = if (memory.hidden) start else side, top = top)) { corner = it }
    val away = memory.hidden || memory.folded
    // The same for every page, so that the scene only moves when the column goes or comes.
    val left = with(LocalDensity.current) { side.roundToPx() }
    ReportCovered(screen.actions, covered(Covered(left = if (away) 0 else left), corner, if (away) IntOffset.Zero else names))
}

private fun covered(sides: Covered, corner: IntOffset, names: IntOffset) =
    sides.copy(cornerRight = corner.x, cornerBottom = corner.y, namesLeft = names.x, namesBottom = names.y)

/** The cover screen: the scene above, the same page wide and low under it. */
@Composable
internal fun CoverLayout(screen: Screen) {
    val memory = screen.memory
    val direction = LocalLayoutDirection.current
    val start = max(screen.safeArea.calculateStartPadding(direction), Edge)
    val end = max(screen.safeArea.calculateEndPadding(direction), Edge)
    val top = screen.safeArea.calculateTopPadding() + 4.dp
    val bottom = max(screen.safeArea.calculateBottomPadding(), Edge)
    var corner by remember { mutableStateOf(IntOffset.Zero) }
    var names by remember { mutableStateOf(IntOffset.Zero) }
    var high by remember { mutableIntStateOf(0) }
    val seen = fold(screen)

    BoxWithConstraints(Modifier.fillMaxSize()) {
        val most = maxHeight * 0.565f  // on the smallest screen it ends right under the names of the pages
        if (memory.folded && !memory.hidden) {
            Row(
                Modifier.align(Alignment.BottomStart).padding(start = start, end = end, bottom = bottom),
                horizontalArrangement = Arrangement.spacedBy(Edge), verticalAlignment = Alignment.CenterVertically,
            ) {
                PlayButton(screen)
                FoldedClock(screen)
            }
        }
        if (!memory.hidden && seen > 0f) {
            Column(
                Modifier
                    .alpha(seen)
                    .keepsUnfolded(memory)
                    .align(Alignment.BottomCenter)
                    .fillMaxWidth()
                    // What opens or another page may cover more for a while; the scene keeps its place meanwhile.
                    .onSizeChanged { if (high == 0 || memory.page == Page.HOME && memory.item == null) high = it.height }
                    .background(lowShade)
                    .blockTouches()
                    .padding(start = start, end = end, top = 20.dp, bottom = bottom),
                verticalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                PageColumn(screen, Modifier.heightIn(max = most))
                PlayRow(screen)
            }
            Nav(screen, Modifier.alpha(seen).fillMaxWidth().padding(top = top, end = 4.dp)) { names = it }
        }
    }
    Notes(screen, seen, Modifier.padding(start = start, top = top)) { corner = it }
    val away = memory.hidden || memory.folded
    ReportCovered(screen.actions, covered(Covered(bottom = if (away) 0 else high), corner, if (away) IntOffset.Zero else names))
}

/** On the picture: what its colors mean, unless everything is hidden, and what must be known at any time. */
@Composable
internal fun Notes(screen: Screen, seen: Float, modifier: Modifier, onCorner: (IntOffset) -> Unit) {
    // Clear of the names at the right edge.
    Column(modifier.padding(end = NavWidth.forWords + 8.dp).onCorner(onCorner), verticalArrangement = Arrangement.spacedBy(4.dp)) {
        if (!screen.memory.hidden && seen > 0f) Legend(screen.legend(screen.state.viewMode), Modifier.alpha(seen))
        WarmLine(screen.state.telemetry.duty)
        FileLine(screen.state)
    }
}

/** Keep the words readable on a bright picture; they have no edge. */
private val sideShade = Brush.horizontalGradient(0f to Color(0xD9000000), 0.8f to Color(0xB3000000), 1f to Color.Transparent)
private val lowShade = Brush.verticalGradient(0f to Color.Transparent, 0.12f to Color(0xB3000000), 1f to Color(0xD9000000))
