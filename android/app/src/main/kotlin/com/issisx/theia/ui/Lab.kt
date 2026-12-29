package com.issisx.theia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Fate
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.LabCell
import com.issisx.theia.model.LabResult
import com.issisx.theia.model.LabState
import com.issisx.theia.model.LabWait
import com.issisx.theia.model.NightLab
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.holdsBack
import com.issisx.theia.model.labWorld
import kotlin.math.roundToInt

/** The night lab: a map of which crashes leave enough in orbit for a moon, and the button that lets the phone fill it. */
@Composable
internal fun LabScreen(screen: Screen, modifier: Modifier, upperHalfOnly: Boolean) {
    val state = screen.state
    val lab = state.lab
    val memory = screen.memory
    val safeArea = screen.safeArea
    val world = state.labWorld
    val results = remember(lab.crashes, world) { NightLab.map(lab.crashes, world) }
    val escapeKms = labEscapeKms(state)
    Box(modifier.background(Ink.black), contentAlignment = Alignment.TopCenter) {
        Column(
            Modifier
                .widthIn(max = 560.dp)
                .padding(if (upperHalfOnly) PaddingValues(top = safeArea.calculateTopPadding()) else safeArea)
                .padding(horizontal = 12.dp),
        ) {
            Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                Txt("Which crash makes a Moon?", Modifier.weight(1f), size = 20.sp, weight = FontWeight.SemiBold)
                IconButton(Glyph.CLOSE, "Close night lab", { memory.lab = false })
            }
            Scrolling(rememberScrollState(), Modifier.padding(bottom = 12.dp), gap = 10.dp) {
                Txt(
                    "Every box is one crash with its own speed and angle. The phone runs them by itself, one after the other, " +
                        "and writes into each box how many Moons of rock stay in orbit.",
                    size = 13.sp, color = Ink.soft,
                )
                if (lab.running == null) {
                    Txt(pickText(results), size = 14.sp, weight = FontWeight.SemiBold)
                }
                LabMap(results, lab, memory.labCell, escapeKms) { cell ->
                    memory.labCell = if (lab.running == null) {
                        screen.actions.markLabCell(cell)
                        cell.takeIf { it !in lab.marked }
                    } else cell.takeIf { it != memory.labCell }
                }
                val chosen = memory.labCell
                if (chosen != null) CellDetails(chosen, results[chosen], screen)
                if (results.isNotEmpty()) Key(results.values)
                Hairline()
                Control(lab, results, screen)
                Txt(
                    (if (world.small) "Here it is always Earth and Theia, with the shares from Setup: " else "Both planets are as in Setup: ") +
                        "${worldText(world)}. Other planets get a map of their own.",
                    size = 11.sp, color = Ink.soft,
                )
            }
        }
    }
}

private val RowHeight = 32.dp
private val SpeedWidth = 48.dp

/** Angles from left to right, speeds from bottom to top. */
@Composable
private fun LabMap(
    results: Map<LabCell, LabResult>, lab: LabState, chosen: LabCell?, escapeKms: Float, onTap: (LabCell) -> Unit,
) {
    Column(verticalArrangement = Arrangement.spacedBy(3.dp)) {
        for (row in NightLab.SPEEDS.indices.reversed()) {
            val speed = ratioText(NightLab.SPEEDS[row], escapeKms)
            Row(horizontalArrangement = Arrangement.spacedBy(3.dp), verticalAlignment = Alignment.CenterVertically) {
                Txt(speed.removeSuffix(" mph"), Modifier.width(SpeedWidth.forWords), size = 11.sp, color = Ink.soft, maxLines = 1)
                for (column in NightLab.ANGLES.indices) {
                    val cell = LabCell(column, row)
                    Square(cell, speed, results[cell], cell == lab.running, cell in lab.marked, cell == chosen, Modifier.weight(1f)) { onTap(cell) }
                }
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(3.dp)) {
            Txt(if (escapeKms > 0) "mph" else "Speed", Modifier.width(SpeedWidth.forWords), size = 11.sp, color = Ink.faint, maxLines = 1)
            for (angle in NightLab.ANGLES) {
                Txt(angleText(angle), Modifier.weight(1f), size = 11.sp, color = Ink.soft, align = TextAlign.Center, maxLines = 1)
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(3.dp)) {
            Txt("", Modifier.width(SpeedWidth.forWords), size = 11.sp)
            Txt("almost head-on", Modifier.weight(1f), size = 11.sp, color = Ink.faint, maxLines = 1)
            Txt("barely a scrape", size = 11.sp, color = Ink.faint, maxLines = 1)
        }
    }
}

@Composable
private fun Square(
    cell: LabCell, speed: String, result: LabResult?, running: Boolean, marked: Boolean, chosen: Boolean, modifier: Modifier,
    onClick: () -> Unit,
) {
    val fill = result?.let(::squareColor) ?: Ink.black
    val edge = when {
        running || marked -> Ink.amber
        chosen -> Ink.text
        else -> Ink.edge
    }
    Box(
        modifier
            .height(RowHeight)
            .background(fill)
            .border(if (chosen || running || marked) 2.dp else 1.dp, edge)
            .semantics {
                contentDescription = "${angleText(cell.angleDeg)} at $speed"
                stateDescription = (if (running) "Running" else result?.let(::squareText) ?: "Not run yet") + if (marked) ", marked" else ""
                selected = marked
            }
            .press(remember { MutableInteractionSource() }, onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        if (running) {
            Txt("now", size = 11.sp, color = if (result?.let(::makesMoon) == true) Ink.black else Ink.amber, weight = FontWeight.SemiBold, maxLines = 1)
        } else if (result != null) {
            Txt(
                squareText(result), size = 11.sp, maxLines = 1,
                weight = if (makesMoon(result)) FontWeight.SemiBold else FontWeight.Normal,
                color = if (makesMoon(result)) Ink.black else Ink.text,
            )
        } else if (marked) Icon(Glyph.CHECK, Ink.amber, 16.dp)
    }
}

/** A disk of this many Moon masses has what it takes; some of it always falls back. */
internal const val MOON_DISK = 1.0

internal fun makesMoon(result: LabResult) = result.fate == Fate.BROKEN && result.diskMassLunar >= MOON_DISK

/** The mass in orbit, or what has become of Theia where it was not torn apart. */
internal fun squareText(result: LabResult): String = when (result.fate) {
    Fate.GONE -> "gone"
    Fate.COMING_BACK -> "back"
    Fate.BROKEN -> fixed(result.diskMassLunar, 1)
}

/** Dark to amber with the mass in orbit, up to twice the Moon's. */
internal fun squareColor(result: LabResult): Color = when (result.fate) {
    Fate.GONE -> Color(0xFF1B2F52)
    Fate.COMING_BACK -> Ink.line
    Fate.BROKEN -> lerp(Ink.raised, Ink.amber, (result.diskMassLunar / 2).toFloat().coerceIn(0f, 1f))
}

/** Only the words that are in the map. */
@Composable
private fun Key(results: Collection<LabResult>) {
    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
        Txt("${fixed(MOON_DISK, 1)} or more can become a moon like ours.", size = 11.sp, color = Ink.soft)
        if (results.any { it.fate == Fate.GONE }) Txt("gone: Theia survived and flew off.", size = 11.sp, color = Ink.soft)
        if (results.any { it.fate == Fate.COMING_BACK }) {
            Txt("back: Theia is still circling and will hit again.", size = 11.sp, color = Ink.soft)
        }
    }
}

/** The speeds in Setup are those of small worlds while the lab still speaks of Earth and Theia: then it is not known. */
private fun labEscapeKms(state: SimUiState): Float = if (state.params.small || state.params.scene) 0f else state.preview.escapeKms

/** What came of one square, and the way to watch that crash with all particles. */
@Composable
private fun CellDetails(cell: LabCell, result: LabResult?, screen: Screen) {
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Txt("${angleText(cell.angleDeg)} at ${ratioText(cell.velocity, labEscapeKms(screen.state))}", size = 13.sp, weight = FontWeight.SemiBold)
            Txt(result?.let(::resultText) ?: "Not run yet", size = 12.sp, color = Ink.soft)
        }
        ReplaceButton(
            "Open in Setup", screen,
            {
                screen.actions.openLabCell(cell)
                screen.memory.openHome()
            },
            Modifier.width(112.dp.forWords),
        )
    }
}

internal fun resultText(r: LabResult): String {
    val orbit = "In orbit ${formatMass(r.diskMassLunar)} Moons, ${formatPercent(r.diskIronPct)} of it iron. Largest piece " +
        "${formatMass(r.moonSeedMassLunar)}. Escaped ${formatPercent(r.escapingPct)} of everything."
    return if (r.crashes > 1) "$orbit Mean of ${r.crashes} crashes." else orbit
}

/** START, STOP, how long it takes, and why it does not go on. */
@Composable
private fun Control(lab: LabState, results: Map<LabCell, LabResult>, screen: Screen) {
    val running = lab.running
    val power = lab.power
    if (running != null) {
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Txt(
                    (if (lab.waiting == null) "Now " else "") + labText(lab, screen.state.preview.escapeKms),
                    size = 14.sp, weight = FontWeight.SemiBold, color = if (lab.waiting == null) Ink.text else Ink.amber,
                )
                Txt("${leftText(lab)} You can turn the screen off.", size = 12.sp, color = Ink.soft)
            }
            Button("Stop", screen.actions::stopLab, Modifier.width(112.dp.forWords))
        }
        return
    }
    var agreed by remember { mutableStateOf(false) }
    val hold = power?.holdsBack(agreed)
    if (power != null && !power.plugged && hold != LabWait.BATTERY) {
        Row(
            Modifier
                .fillMaxWidth()
                .semantics { stateDescription = if (agreed) "Ticked" else "Not ticked" }
                .press(remember { MutableInteractionSource() }, role = Role.Checkbox) { agreed = !agreed }
                .padding(vertical = 4.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp), verticalAlignment = Alignment.CenterVertically,
        ) {
            TickBox(agreed, 22.dp)
            Txt(
                "No charger connected. I know that running on battery will probably drain my phone overnight. " +
                    "The lab only stops at ${NightLab.RESERVE} %.",
                Modifier.weight(1f), size = 12.sp,
            )
        }
    }
    val start = { screen.actions.startLab(withoutCharger = agreed) }
    val label = startText(lab.marked, results)
    if (power != null && hold == null) {
        ReplaceButton(label, screen, start, Modifier.fillMaxWidth(), ButtonKind.PRIMARY)
    } else {
        Button(label, {}, Modifier.fillMaxWidth(), enabled = false)
    }
    Txt(
        when {
            hold == LabWait.BATTERY -> "The battery is below ${NightLab.RESERVE} %. Charge it first."
            hold == LabWait.CHARGER -> "Connect the charger, or tick the box."
            else -> durationText(lab, NightLab.plan(lab.marked, results).size) +
                " You can turn the screen off." + if (power?.plugged == true) " It pauses while the charger is off." else ""
        },
        size = 12.sp, color = Ink.soft,
    )
}

/** What the boxes are for. Without a mark the button does what is left of the map. */
internal fun pickText(results: Map<LabCell, LabResult>): String {
    val all = NightLab.cells.size
    return "Tap the boxes you want. Tap none, and it runs " + when (val left = all - results.size) {
        all -> "all $all."
        0 -> "all $all again."
        1 -> "the one that is still empty."
        else -> "the $left that are still empty."
    }
}

/** What the button does: "Run these 3 crashes", "Run all 56", "Run the other 44", "Run all 56 again". */
internal fun startText(marked: Set<LabCell>, results: Map<LabCell, LabResult>): String {
    val all = NightLab.cells.size
    return when {
        marked.size == 1 -> "Run this crash"
        marked.isNotEmpty() -> "Run these ${marked.size} crashes"
        results.isEmpty() -> "Run all $all"
        results.size < all -> "Run the other ${all - results.size}"
        else -> "Run all $all again"
    }
}

/** How long a crash takes on this phone, in seconds, from the last ones; null before the first. */
internal fun secondsEach(lab: LabState): Double? = lab.crashes.takeLast(10).map { it.seconds }.ifEmpty { null }?.average()

/** "About 6 min each, 5 h 36 min in all.", as far as this phone has shown it. */
internal fun durationText(lab: LabState, crashes: Int): String {
    val each = secondsEach(lab) ?: return "After the first crash you see here how long the rest takes."
    return if (crashes == 1) "About ${timeText(each)}." else "About ${timeText(each)} each, ${timeText(each * crashes)} in all."
}

/** "12 left, about 1 h 12 min." The one under way counts. */
internal fun leftText(lab: LabState): String {
    val count = if (lab.left == 1) "The last one" else "${lab.left} left"
    val each = secondsEach(lab) ?: return "$count."
    return "$count, about ${timeText(each * lab.left)}."
}

internal fun timeText(seconds: Double): String {
    val minutes = (seconds / 60).roundToInt()
    return when {
        seconds < 90 -> "${fixed(seconds, 0)} s"
        minutes < 90 -> "$minutes min"
        minutes % 60 == 0 -> "${minutes / 60} h"
        else -> "${minutes / 60} h ${minutes % 60} min"
    }
}

/** The settings that a map is for. */
internal fun worldText(p: ImpactParams): String = buildList {
    add("Theia ${shareText(p.massRatio)}")
    add("iron ${shareText(p.coreFraction)}")
    if (p.earthSpin != 0f) add("Earth's day ${dayText(p.earthSpin)}")
    if (p.theiaSpin != 0f) add("Theia's day ${dayText(p.theiaSpin)}")
    add("cooling ${coolingValue(p.coolingBoost)}")
    if (p.realRock) add("real rock")
}.joinToString(", ")
