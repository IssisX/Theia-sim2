package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Experiment
import com.issisx.theia.model.Filing
import com.issisx.theia.model.RunMode
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

private fun savedAt(millis: Long): String = SimpleDateFormat("d MMM HH:mm", Locale.US).format(Date(millis))

/** Saving the run on screen, the runs saved before, and the lab that makes them by the dozen. */
@Composable
internal fun RunsPage(screen: Screen) {
    if (screen.state.telemetry.mode != RunMode.STAGED) SaveButton(screen, Modifier.fillMaxWidth())
    RunList(screen)
    Choice("Night lab", "Crash after crash, by itself", false, Modifier.fillMaxWidth().padding(top = 4.dp), { screen.memory.lab = true }) {
        Icon(Glyph.MOON, Ink.amber, 18.dp, Modifier.padding(horizontal = 6.dp))
    }
}

private fun shownRuns(screen: Screen) =
    screen.state.experiments.filter { it.id !in screen.memory.deleted && it.id != screen.memory.pendingDelete }

/** The saved runs, a line each. A tap on one opens its details and the rest of its buttons. */
@Composable
private fun RunList(screen: Screen) {
    val memory = screen.memory
    val shown = shownRuns(screen)
    val picked = memory.picked.filter { id -> shown.any { it.id == id } }
    val pending = screen.state.experiments.firstOrNull { it.id == memory.pendingDelete }
    if (pending != null) {
        Row(
            Modifier.fillMaxWidth().background(Ink.raised, Corner).padding(start = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Txt("Deleted ${pending.name}", Modifier.weight(1f), size = 12.sp, maxLines = 1)
            Button("Undo", { memory.pendingDelete = null }, Modifier.width(LoadWidth.forWords))
        }
    }
    if (picked.size == 2) Button("Compare the two", { memory.comparing = true }, Modifier.fillMaxWidth(), ButtonKind.PRIMARY)
    else if (shown.isEmpty()) Txt("No saved runs yet.", Modifier.padding(4.dp), size = 12.sp, color = Ink.soft)
    else Heading("Saved runs", trailing = if (picked.size == 1) "Pick one more" else "Tap one for more")
    val runs = shown.sortedByDescending { it.savedAtMillis }
    OpeningList(
        runs, 1, runs.firstOrNull { it.id == memory.openRun },
        cell = { run -> key(run.id) { RunRow(run, run.id in picked, screen) } },
        more = { run -> key(run.id) { RunDetails(run, run.id in picked, screen) } },
    )
}

private val LoadWidth = 64.dp

/** Whether there is a run on screen that would be lost to another one. */
internal fun unsaved(screen: Screen) = screen.state.run { telemetry.mode != RunMode.STAGED && currentExperimentId == null }

/** A button that puts something else in the place of the run on screen. Asks for a second tap when that is not saved. */
@Composable
internal fun ReplaceButton(
    label: String, screen: Screen, onReplace: () -> Unit, modifier: Modifier = Modifier, kind: ButtonKind = ButtonKind.NORMAL,
    height: Dp = Cell, size: TextUnit = 12.sp,
) = if (unsaved(screen)) ConfirmButton(label, onReplace, modifier, kind, height, size) else Button(label, onReplace, modifier, kind, height = height, size = size)

/** Saves the whole run so far. A running one is paused first, so that what is saved is what is on screen. */
@Composable
private fun SaveButton(screen: Screen, modifier: Modifier) {
    val state = screen.state
    val running = state.telemetry.mode == RunMode.RUNNING
    val filing = state.filing
    Button(
        when {
            filing is Filing.Saving -> savingText(filing.progress)
            !unsaved(screen) -> "Saved"
            running -> "Pause and save"
            else -> "Save run"
        },
        { screen.actions.saveExperiment(defaultRunName(state.params, state.experiments.map { it.name })) },
        modifier, if (filing == null && unsaved(screen)) ButtonKind.PRIMARY else ButtonKind.NORMAL,
        enabled = filing == null && unsaved(screen), height = Touch, size = 16.sp,
    )
}

/** Puts a saved run on screen and gets out of the way. Asks for a second tap when that costs the present run. */
@Composable
private fun LoadButton(label: String, run: Experiment, screen: Screen, modifier: Modifier) {
    val open = run.id == screen.state.currentExperimentId
    val load = {
        screen.actions.loadExperiment(run.id)
        screen.memory.openHome()
    }
    when {
        open -> Button("Open", {}, modifier, enabled = false)
        screen.state.filing != null -> Button(label, {}, modifier, enabled = false)
        else -> ReplaceButton(label, screen, load, modifier)
    }
}

@Composable
private fun RunRow(run: Experiment, picked: Boolean, screen: Screen) {
    val memory = screen.memory
    val open = memory.openRun == run.id
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Row(
        Modifier
            .heightIn(min = RunHeight)
            .clip(Corner)
            .background(Ink.field(pressed))
            .semantics {
                selected = picked
                stateDescription = if (open) "Open" else "Closed"
            }
            .press(interaction) { memory.openRun = if (open) null else run.id }
            .padding(start = 8.dp, end = 4.dp),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f).padding(vertical = 4.dp)) {
            Txt(run.name, size = 14.sp, color = if (picked) Ink.amber else Ink.text, weight = FontWeight.SemiBold, shadow = true)
            Txt("${savedAt(run.savedAtMillis)}, ${sizeText(run)}", size = 11.sp, color = Ink.soft, shadow = true)
        }
        // The line under the name says what there is to load.
        LoadButton("Load", run, screen, Modifier.width(LoadWidth.forWords))
    }
}

private val RunHeight = 42.dp

private fun sizeText(run: Experiment) = if (run.fileBytes > 0) formatBytes(run.fileBytes) else "setup only"

@Composable
private fun RunDetails(run: Experiment, picked: Boolean, screen: Screen) {
    val actions = screen.actions
    val memory = screen.memory
    var draft by remember { mutableStateOf<String?>(null) }
    val editing = draft
    if (editing != null) {
        fun commit() {
            val name = (draft ?: return).trim()
            if (name.isNotEmpty() && name != run.name) actions.renameExperiment(run.id, name)
            draft = null
        }
        Row(horizontalArrangement = Arrangement.spacedBy(Gap)) {
            BasicTextField(
                value = editing,
                onValueChange = { draft = it.replace(Regex("\\s+"), " ").take(60) },  // what is pasted can have line breaks
                singleLine = true,
                textStyle = TextStyle(color = Ink.text, fontSize = 13.sp, fontFamily = LocalFonts.current.sans),
                cursorBrush = SolidColor(Ink.amber),
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done),
                keyboardActions = KeyboardActions(onDone = { commit() }),
                decorationBox = { field ->
                    Box(
                        Modifier.height(Cell).background(Ink.black, Corner).border(1.dp, Ink.amber, Corner).padding(horizontal = 8.dp),
                        contentAlignment = Alignment.CenterStart,
                    ) { field() }
                },
                modifier = Modifier.weight(1f).semantics { contentDescription = "Run name" },
            )
            Button("Keep name", ::commit)
            Button("Cancel", { draft = null }, kind = ButtonKind.QUIET)
        }
        return
    }
    Column(verticalArrangement = Arrangement.spacedBy(Gap)) {
        Txt("${paramsSummary(run.params)}, ${particleLabel(run.particles)} particles", size = 11.sp, color = Ink.soft)
        Txt(
            (if (run.params.galaxies) "In galaxies ${formatPercent(run.outcome.wholePct)}, flying off " else if (run.params.scene) "Whole ${formatPercent(run.outcome.wholePct)}, swallowed ${formatPercent(run.outcome.swallowedPct)}, flying off " else "Disk ${massWithUnit(run.outcome.diskMassLunar, run.params)}, escaping ") +
                "${formatPercent(run.outcome.escapingPct)}, " +
                "after ${if (run.params.galaxies) clockWithUnit(run.hours, run.params) else formatHours(run.hours)}",
            size = 11.sp,
        )
        FitGrid(3, Modifier.fillMaxWidth()) {
            Tick("Compare", picked, { memory.pick(run.id) }, Modifier.padding(vertical = 2.dp))
            Button("Rename", { draft = run.name })
            Button("Delete", { memory.delete(run.id, actions) })
        }
    }
}

/** Two saved runs side by side. Lines that differ are bright; lines that match are dimmed. */
@Composable
internal fun CompareScreen(
    a: Experiment,
    b: Experiment,
    screen: Screen,
    modifier: Modifier,
    upperHalfOnly: Boolean,
) {
    val safeArea = screen.safeArea
    Box(modifier.background(Ink.black), contentAlignment = Alignment.TopCenter) {
        Column(
            Modifier
                .widthIn(max = 640.dp)
                .padding(if (upperHalfOnly) PaddingValues(top = safeArea.calculateTopPadding()) else safeArea)
                .padding(horizontal = 12.dp),
        ) {
            Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                Txt("Compare runs", Modifier.weight(1f), size = 17.sp, weight = FontWeight.SemiBold)
                IconButton(Glyph.CLOSE, "Close comparison", { screen.memory.comparing = false })
            }
            val runs = listOf("A" to a, "B" to b)
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Spacer(Modifier.weight(1f))
                for ((tag, run) in runs) LoadButton("Load $tag", run, screen, Modifier.weight(1f))
            }
            Scrolling(rememberScrollState(), Modifier.padding(top = 8.dp, bottom = 12.dp), gap = 0.dp) {
                // Names can take many lines. They scroll along, so that there is always room for the rest.
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Spacer(Modifier.weight(1f))
                    for ((tag, run) in runs) {
                        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                            Txt("Run $tag", size = 11.sp, color = Ink.soft)
                            Txt(run.name, size = 13.sp, weight = FontWeight.SemiBold)
                        }
                    }
                }
                Section("Inputs", inputRows(a, b))
                Section("Outcomes", outcomeRows(a, b))
            }
        }
    }
}

@Composable
private fun Section(title: String, rows: List<CompareRow>) {
    Heading(title, Modifier.padding(top = 4.dp, bottom = 4.dp))
    Hairline()
    for (row in rows) {
        Row(
            Modifier.fillMaxWidth().padding(vertical = 6.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Txt(row.label, Modifier.weight(1f), size = 12.sp, color = if (row.differs) Ink.text else Ink.faint)
            Value(row.a, row, row.bars?.first, row.badA, Modifier.weight(1f))
            Value(row.b, row, row.bars?.second, row.badB, Modifier.weight(1f))
        }
        Hairline()
    }
}

@Composable
private fun Value(text: String, row: CompareRow, bar: Float?, bad: Boolean, modifier: Modifier) {
    val tint: Color = when (row.tint) {
        Tint.IRON -> Ink.cyan
        Tint.ESCAPING -> Ink.blue
        Tint.NONE -> Ink.soft
    }
    Column(modifier, verticalArrangement = Arrangement.spacedBy(3.dp)) {
        Txt(
            text,
            size = 13.sp,
            weight = if (row.differs) FontWeight.SemiBold else FontWeight.Normal,
            color = if (bad) Ink.red else if (row.differs) Ink.text else Ink.faint,
        )
        if (bar != null) {
            Canvas(Modifier.fillMaxWidth().height(4.dp)) {
                drawRect(Ink.line)
                drawRect(if (row.differs) tint else Ink.edge, size = Size(size.width * bar, size.height))
            }
        }
    }
}
