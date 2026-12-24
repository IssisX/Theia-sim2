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
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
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
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Experiment
import com.issisx.theia.model.Filing
import com.issisx.theia.model.RunMode
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

private fun savedAt(millis: Long): String = SimpleDateFormat("d MMM, HH:mm", Locale.US).format(Date(millis))

/** Save this run; and the saved ones, a line each. A tap on one opens its details and the rest of its buttons. */
@Composable
internal fun RunsPage(screen: Screen, wide: Boolean) {
    val experiments = screen.state.experiments
    val memory = screen.memory
    val shown = experiments.filter { it.id !in memory.deleted && it.id != memory.pendingDelete }
    val picked = memory.picked.filter { id -> shown.any { it.id == id } }
    val saves = screen.state.telemetry.mode != RunMode.STAGED
    if (saves || picked.isNotEmpty()) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(Gap), verticalAlignment = Alignment.CenterVertically) {
            if (saves) SaveButton(screen, Modifier.weight(1f))
            when (picked.size) {
                1 -> Txt("Pick one more to compare", Modifier.weight(1f).padding(horizontal = 4.dp), size = 11.sp, color = Ink.soft)
                2 -> Button("Compare the two", { memory.comparing = true }, Modifier.weight(1f), ButtonKind.PRIMARY)
            }
        }
    }
    val pending = experiments.firstOrNull { it.id == memory.pendingDelete }
    if (pending != null) {
        Row(
            Modifier.fillMaxWidth().background(Ink.raised, Corner).padding(start = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Txt("Deleted ${pending.name}", Modifier.weight(1f), size = 12.sp, maxLines = 1)
            Button("Undo", { memory.pendingDelete = null }, Modifier.width(LoadWidth.forWords))
        }
    }
    if (shown.isEmpty()) Txt("No saved runs yet.", Modifier.padding(4.dp), size = 12.sp, color = Ink.soft)
    val runs = shown.sortedByDescending { it.savedAtMillis }
    OpeningList(
        runs, if (wide) 2 else 1, runs.firstOrNull { it.id == memory.openRun },
        cell = { run, modifier -> key(run.id) { RunRow(run, run.id in picked, screen, modifier) } },
        more = { run -> key(run.id) { RunDetails(run, run.id in picked, screen, wide) } },
    )
}

private val LoadWidth = 78.dp

/** Whether there is a run on screen that would be lost to another one. */
internal fun unsaved(screen: Screen) = screen.state.run { telemetry.mode != RunMode.STAGED && currentExperimentId == null }

/** A button that puts something else in the place of the run on screen. Asks for a second tap when that is not saved. */
@Composable
internal fun ReplaceButton(
    label: String, screen: Screen, onReplace: () -> Unit, modifier: Modifier = Modifier, kind: ButtonKind = ButtonKind.NORMAL,
) = if (unsaved(screen)) ConfirmButton(label, onReplace, modifier, kind) else Button(label, onReplace, modifier, kind)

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
        {
            if (running) screen.actions.pause()
            screen.actions.saveExperiment(defaultRunName(state.params, state.experiments.map { it.name }))
        },
        modifier, enabled = filing == null && unsaved(screen),
    )
}

/** Puts a saved run on screen and gets out of the way. Asks for a second tap when that costs the present run. */
@Composable
private fun LoadButton(label: String, run: Experiment, screen: Screen, modifier: Modifier) {
    val open = run.id == screen.state.currentExperimentId
    val load = {
        screen.actions.loadExperiment(run.id)
        screen.memory.comparing = false
        screen.memory.panel = Panel.NONE
    }
    when {
        open -> Button("Open now", {}, modifier, enabled = false)
        screen.state.filing != null -> Button(label, {}, modifier, enabled = false)
        else -> ReplaceButton(label, screen, load, modifier)
    }
}

@Composable
private fun RunRow(run: Experiment, picked: Boolean, screen: Screen, modifier: Modifier) {
    val memory = screen.memory
    val open = memory.openRun == run.id
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Row(
        modifier
            .height(RunHeight)
            .clip(Corner)
            .background(if (pressed) Ink.line else Ink.raised)
            .border(1.dp, if (picked) Ink.amber else Color.Transparent, Corner)
            .semantics {
                selected = picked
                stateDescription = if (open) "Open" else "Closed"
            }
            .press(interaction) { memory.openRun = if (open) null else run.id }
            .padding(start = 8.dp, end = (RunHeight - Cell) / 2),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Icon(if (open) Glyph.UP else Glyph.DOWN, Ink.soft, 9.dp)
        Column(Modifier.weight(1f)) {
            Txt(run.name, size = 12.sp, weight = FontWeight.Medium, maxLines = 1)
            Txt("${sizeText(run)} · ${savedAt(run.savedAtMillis)}", size = 10.sp, color = Ink.soft, maxLines = 1)
        }
        LoadButton(if (run.fileBytes > 0) "Load" else "Load setup", run, screen, Modifier.width(LoadWidth.forWords))
    }
}

private val RunHeight = 42.dp

private fun sizeText(run: Experiment) = if (run.fileBytes > 0) formatBytes(run.fileBytes) else "Setup only"

@Composable
private fun RunDetails(run: Experiment, picked: Boolean, screen: Screen, wide: Boolean) {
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
                onValueChange = { draft = it.take(60) },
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
    val facts: @Composable (Modifier) -> Unit = {
        Column(it) {
            Txt("${paramsSummary(run.params)}, ${particleLabel(run.particles)} particles", size = 11.sp, color = Ink.soft)
            Txt(
                "Disk ${formatMass(run.outcome.diskMassLunar)} Moons, escaping ${formatPercent(run.outcome.escapingPct)}, " +
                    "after ${formatHours(run.hours)}",
                size = 11.sp,
            )
        }
    }
    val buttons: @Composable (Modifier) -> Unit = {
        Chip("Compare", picked, { memory.pick(run.id) }, it, role = Role.Checkbox)
        Chip("Rename", false, { draft = run.name }, it, role = Role.Button)
        Chip("Delete", false, { memory.delete(run.id, actions) }, it, role = Role.Button)
    }
    if (wide) {
        Row(
            Modifier.padding(start = 8.dp),
            horizontalArrangement = Arrangement.spacedBy(Gap), verticalAlignment = Alignment.CenterVertically,
        ) {
            facts(Modifier.weight(1f))
            buttons(Modifier.width(60.dp.forWords))
        }
    } else {
        Column(verticalArrangement = Arrangement.spacedBy(Gap)) {
            facts(Modifier.padding(horizontal = 8.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(Gap)) { buttons(Modifier.weight(1f)) }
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
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Spacer(Modifier.weight(1f))
                for ((tag, run) in listOf("A" to a, "B" to b)) {
                    Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(4.dp)) {
                        Txt("Run $tag", size = 11.sp, color = Ink.soft)
                        Box(Modifier.height(36.dp)) {
                            Txt(run.name, size = 13.sp, weight = FontWeight.SemiBold, maxLines = 2)
                        }
                        LoadButton("Load $tag", run, screen, Modifier.fillMaxWidth())
                    }
                }
            }
            Column(Modifier.padding(top = 8.dp).verticalScroll(rememberScrollState()).padding(bottom = 12.dp)) {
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
            maxLines = 1,
        )
        if (bar != null) {
            Canvas(Modifier.fillMaxWidth().height(4.dp)) {
                drawRect(Ink.line)
                drawRect(if (row.differs) tint else Ink.edge, size = Size(size.width * bar, size.height))
            }
        }
    }
}
