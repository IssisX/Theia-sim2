package com.issisx.theia.ui

import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.Saver
import androidx.compose.runtime.saveable.listSaver
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.boundsInRoot
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Covered
import com.issisx.theia.model.Kind
import com.issisx.theia.model.LabCell
import com.issisx.theia.model.Posture
import com.issisx.theia.model.RunMode
import com.issisx.theia.model.SimActions
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.ViewMode
import com.issisx.theia.model.kind
import kotlin.math.roundToInt
import kotlinx.coroutines.delay

data class TheiaFonts(val sans: FontFamily, val mono: FontFamily)

data class LegendBand(val title: String, val colors: List<Color>, val labels: List<String>)

/**
 * The whole interface around the 3D surface.
 *
 * [playhead] is the shown time over endHours. It changes every frame, so it is only
 * ever read while drawing or placing. [back] is the system's back gesture. [viewport] calls its
 * onTap for a tap on the picture that was neither a drag nor a pinch.
 */
@Composable
fun SimulatorScreen(
    state: SimUiState,
    actions: SimActions,
    posture: Posture,
    fonts: TheiaFonts,
    safeArea: PaddingValues,
    playhead: () -> Float,
    legend: (ViewMode) -> List<LegendBand>,
    back: @Composable (enabled: Boolean, onBack: () -> Unit) -> Unit,
    viewport: @Composable (Modifier, onTap: () -> Unit) -> Unit,
) {
    val memory = rememberSaveable(saver = UiMemory.Saver) { UiMemory() }
    val aiming = state.aiming && state.telemetry.mode == RunMode.STAGED
    back(memory.comparing || memory.lab || aiming || memory.hidden || memory.page != Page.HOME) {
        when {
            memory.comparing -> memory.comparing = false
            memory.lab -> memory.lab = false
            memory.hidden -> memory.hidden = false
            memory.page != Page.HOME -> memory.open(Page.HOME)
            else -> actions.setAiming(false)
        }
    }
    SimulatorContent(state, actions, posture, fonts, safeArea, playhead, legend, memory, viewport)
}

/** What the controls show: the crash itself, or one of three pages about it in the same place. */
internal enum class Page(val title: String) { HOME("Crash"), LOOK("Look"), DATA("Data"), RUNS("Runs") }

/** The lines that open to show their control or more, one at a time. */
internal enum class Item { WORLDS, MASS, CORE, EARTH_SPIN, THEIA_SPIN, COOLING, SEED, PARTICLES, PACE, SETUP, AWAY, FIRST, SECOND, PUSH }

/** What the interface remembers on its own, kept across folding and unfolding. */
internal class UiMemory {
    var page by mutableStateOf(Page.HOME)
    val scrolls = List(Page.values().size) { ScrollState(0) }
    var item by mutableStateOf<Item?>(null)
    /** Nothing but the picture. */
    var hidden by mutableStateOf(false)
    /** Only the clock and the button to pause: a run plays and nobody has touched the controls for a while. */
    var folded by mutableStateOf(false)
    /** Counts touches on the controls, which keep them unfolded. */
    var touches by mutableIntStateOf(0)
    /** A finger is on them. */
    var held by mutableStateOf(false)
    var replaySpeed by mutableFloatStateOf(1f)
    var replayDirection by mutableIntStateOf(1)
    /** The saved run whose details and buttons are open. */
    var openRun by mutableStateOf<Long?>(null)
    /** Saved runs picked for comparison, at most two, oldest pick first. */
    var picked by mutableStateOf(listOf<Long>())
    var comparing by mutableStateOf(false)
    /** The night lab is open, and which of its squares. */
    var lab by mutableStateOf(false)
    var labCell by mutableStateOf<LabCell?>(null)
    /** A deleted run that can still be brought back, and runs already handed to the app. */
    var pendingDelete by mutableStateOf<Long?>(null)
    var deleted by mutableStateOf(setOf<Long>())

    /** Opens a page, or goes back to the crash if it is open already. */
    fun open(which: Page) {
        page = if (page == which) Page.HOME else which
        hidden = false
    }

    /** A tap on the picture brings the controls back, or takes them away. */
    fun tapPicture() {
        if (folded) unfold() else hidden = !hidden
    }

    fun unfold() {
        folded = false
        touches++
    }

    fun toggle(which: Item) {
        item = if (item == which) null else which
    }

    private var wasStaged: Boolean? = null

    /** A run has other lines than a crash before its start. One left open there would keep the controls from folding. */
    fun follow(staged: Boolean) {
        if (wasStaged == !staged) item = null
        wasStaged = staged
    }

    fun openHome() {
        lab = false
        comparing = false
        item = null
        page = Page.HOME
    }

    /** Which way a replay runs and how fast. One that is playing goes by it at once, one at rest waits for the play button. */
    fun chooseReplay(direction: Int, speed: Float, playing: Boolean, actions: SimActions) {
        replayDirection = direction
        replaySpeed = speed
        if (playing) actions.replay(direction * speed)
    }

    fun pick(id: Long) {
        picked = if (id in picked) picked - id else (picked + id).takeLast(2)
    }

    fun delete(id: Long, actions: SimActions) {
        commitDelete(actions)
        pendingDelete = id
        picked = picked - id
    }

    fun commitDelete(actions: SimActions) {
        val id = pendingDelete ?: return
        pendingDelete = null
        deleted = deleted + id
        actions.deleteExperiment(id)
    }

    companion object {
        val Saver: Saver<UiMemory, Any> = listSaver<UiMemory, Any>(
            save = {
                listOf(
                    it.page.ordinal, it.item?.ordinal ?: -1, it.hidden, it.replaySpeed,
                    it.replayDirection, it.picked.toLongArray(), it.comparing, it.lab,
                )
            },
            restore = { v ->
                UiMemory().apply {
                    page = Page.values()[v[0] as Int]
                    item = Item.values().getOrNull(v[1] as Int)
                    hidden = v[2] as Boolean
                    replaySpeed = v[3] as Float
                    replayDirection = v[4] as Int
                    picked = (v[5] as LongArray).toList()
                    comparing = v[6] as Boolean
                    lab = v[7] as Boolean
                }
            },
        )
    }
}

@Composable
internal fun SimulatorContent(
    state: SimUiState,
    actions: SimActions,
    posture: Posture,
    fonts: TheiaFonts,
    safeArea: PaddingValues,
    playhead: () -> Float,
    legend: (ViewMode) -> List<LegendBand>,
    memory: UiMemory,
    viewport: @Composable (Modifier, onTap: () -> Unit) -> Unit,
) {
    CompositionLocalProvider(LocalFonts provides fonts) {
        val density = LocalDensity.current
        val tabletop = posture as? Posture.Tabletop
        // Where the picture and full-screen messages go: all of it, or the half above the hinge.
        val upper = if (tabletop == null) {
            Modifier.fillMaxSize()
        } else {
            Modifier.fillMaxWidth().height(with(density) { tabletop.hingeTop.toDp() })
        }

        // A delete becomes final a few seconds later, or when the interface goes away.
        val currentActions by rememberUpdatedState(actions)
        LaunchedEffect(memory.pendingDelete) {
            if (memory.pendingDelete != null) {
                delay(5000)
                memory.commitDelete(currentActions)
            }
        }
        DisposableEffect(memory) { onDispose { memory.commitDelete(currentActions) } }
        LaunchedEffect(state.experiments) {
            memory.deleted = memory.deleted.filter { id -> state.experiments.any { it.id == id } }.toSet()
        }

        val staged = state.telemetry.mode == RunMode.STAGED
        LaunchedEffect(memory, staged) { memory.follow(staged) }

        Box(Modifier.fillMaxSize().background(Ink.black)) {
            val fatal = state.fatalError
            if (fatal != null) {
                FatalMessage(fatal, actions, upper.padding(safeArea))
            } else {
                // One call site in every posture, so folding does not recreate the 3D surface.
                val placing = staged && state.kind == Kind.SANDBOX
                viewport(upper) { if (!placing) memory.tapPicture() }
                // There a tap may be for a body. The engine knows, and counts those beside all of them.
                var taps by remember { mutableIntStateOf(state.taps) }
                LaunchedEffect(state.taps) {
                    if (taps != state.taps) memory.tapPicture()
                    taps = state.taps
                }
                val screen = Screen(state, actions, safeArea, playhead, legend, memory, low = posture !is Posture.Unfolded)
                when (posture) {
                    is Posture.Cover -> CoverLayout(screen)
                    is Posture.Unfolded -> OpenLayout(screen)
                    is Posture.Tabletop -> TabletopLayout(screen, posture)
                }
                if (memory.lab) LabScreen(screen, upper.blockTouches(), tabletop != null)
                if (memory.comparing) {
                    val pair = memory.picked.mapNotNull { id -> state.experiments.firstOrNull { it.id == id } }
                    if (pair.size == 2) {
                        CompareScreen(pair[0], pair[1], screen, upper.blockTouches(), tabletop != null)
                    }
                }
            }
        }
    }
}

/** What every layout is built from. */
internal class Screen(
    val state: SimUiState,
    val actions: SimActions,
    val safeArea: PaddingValues,
    val playhead: () -> Float,
    val legend: (ViewMode) -> List<LegendBand>,
    val memory: UiMemory,
    /** The controls lie below the picture, wide and low. Otherwise they stand beside it, narrow and high. */
    val low: Boolean,
)

/** Tells the renderer how much of the picture is covered, when that changes. */
@Composable
internal fun ReportCovered(actions: SimActions, area: Covered) {
    LaunchedEffect(area) { actions.setCovered(area) }
}

/** Reports the lower right corner of a panel, in pixels of the picture. */
internal fun Modifier.onCorner(report: (IntOffset) -> Unit): Modifier = onGloballyPositioned {
    val bounds = it.boundsInRoot()
    report(IntOffset(bounds.right.roundToInt(), bounds.bottom.roundToInt()))
}

@Composable
private fun FatalMessage(error: String, actions: SimActions, modifier: Modifier) {
    Box(modifier.padding(24.dp), contentAlignment = Alignment.Center) {
        Column(
            Modifier.widthIn(max = 420.dp).verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(12.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            Txt("The simulation cannot run", size = 20.sp, color = Ink.red, weight = FontWeight.SemiBold, align = TextAlign.Center)
            Txt(
                "The 3D engine reported a problem it cannot recover from:",
                size = 14.sp, color = Ink.soft, align = TextAlign.Center,
            )
            Box(Modifier.fillMaxWidth().panel().padding(12.dp)) {
                Txt(error, size = 12.sp, mono = true)
            }
            Txt(
                "Close Theia completely and open it again. If the message comes back, " +
                    "this device's graphics driver cannot run the physics.",
                size = 14.sp, color = Ink.soft, align = TextAlign.Center,
            )
            Button("Copy report", actions::copyReport)
        }
    }
}
