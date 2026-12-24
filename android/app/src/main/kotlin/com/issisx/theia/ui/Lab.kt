package com.issisx.theia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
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
import com.issisx.theia.model.holdsBack

/** The night lab: a map of which crashes leave enough in orbit for a moon, and the button that lets the phone fill it. */
@Composable
internal fun LabScreen(screen: Screen, modifier: Modifier, upperHalfOnly: Boolean) {
    val state = screen.state
    val lab = state.lab
    val memory = screen.memory
    val safeArea = screen.safeArea
    val results = remember(lab.crashes, state.params) { NightLab.map(lab.crashes, state.params) }
    Box(modifier.background(Ink.black), contentAlignment = Alignment.TopCenter) {
        Column(
            Modifier
                .widthIn(max = 560.dp)
                .padding(if (upperHalfOnly) PaddingValues(top = safeArea.calculateTopPadding()) else safeArea)
                .padding(horizontal = 12.dp),
        ) {
            Row(Modifier.fillMaxWidth().padding(vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                Txt("Night lab", Modifier.weight(1f), size = 17.sp, weight = FontWeight.SemiBold)
                IconButton(Glyph.CLOSE, "Close night lab", { memory.lab = false })
            }
            Column(
                Modifier.verticalScroll(rememberScrollState()).padding(bottom = 12.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Txt("Moon masses left in orbit, for planets as in Setup: ${worldText(state.params)}.", size = 12.sp, color = Ink.soft)
                LabMap(results, lab.running, memory.labCell) { memory.labCell = it.takeIf { cell -> cell != memory.labCell } }
                Key()
                val chosen = memory.labCell
                if (chosen != null) CellDetails(chosen, results[chosen], screen)
                Hairline()
                Control(lab, screen)
            }
        }
    }
}

private val RowHeight = 32.dp
private val SpeedWidth = 44.dp

/** Angles from left to right, speeds from bottom to top. */
@Composable
private fun LabMap(results: Map<LabCell, LabResult>, running: LabCell?, chosen: LabCell?, onPick: (LabCell) -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
        for (row in NightLab.SPEEDS.indices.reversed()) {
            Row(horizontalArrangement = Arrangement.spacedBy(2.dp), verticalAlignment = Alignment.CenterVertically) {
                Txt("${fixed(NightLab.SPEEDS[row], 2)}×", Modifier.width(SpeedWidth.forWords), size = 11.sp, color = Ink.soft, maxLines = 1)
                for (column in NightLab.ANGLES.indices) {
                    val cell = LabCell(column, row)
                    Square(cell, results[cell], cell == running, cell == chosen, Modifier.weight(1f)) { onPick(cell) }
                }
            }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(2.dp)) {
            Txt("Speed", Modifier.width(SpeedWidth.forWords), size = 11.sp, color = Ink.faint, maxLines = 1)
            for (angle in NightLab.ANGLES) {
                Txt(angleText(angle), Modifier.weight(1f), size = 11.sp, color = Ink.soft, align = TextAlign.Center, maxLines = 1)
            }
        }
    }
}

@Composable
private fun Square(
    cell: LabCell, result: LabResult?, running: Boolean, chosen: Boolean, modifier: Modifier, onClick: () -> Unit,
) {
    val fill = result?.let(::squareColor) ?: Ink.black
    Box(
        modifier
            .height(RowHeight)
            .background(fill)
            .border(if (chosen || running) 2.dp else 1.dp, if (chosen) Ink.text else if (running) Ink.amber else Ink.line)
            .semantics {
                contentDescription = "${angleText(cell.angleDeg)} at ${fixed(cell.velocity, 2)}×"
                stateDescription = if (running) "Running" else result?.let(::squareText) ?: "Not run yet"
                selected = chosen
            }
            .press(remember { MutableInteractionSource() }, onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        if (running && result == null) Txt("now", size = 11.sp, color = Ink.amber, maxLines = 1)
        if (result != null) {
            Txt(
                squareText(result), size = 11.sp, maxLines = 1,
                weight = if (makesMoon(result)) FontWeight.SemiBold else FontWeight.Normal,
                color = if (result.fate == Fate.BROKEN && result.diskMassLunar >= 1) Ink.black else Ink.text,
            )
        }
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

@Composable
private fun Key() {
    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
        Txt("${fixed(MOON_DISK, 1)} or more can become a moon like ours.", size = 11.sp, color = Ink.soft)
        Txt("gone: Theia survived and flew off. back: Theia is still circling and will hit again.", size = 11.sp, color = Ink.soft)
    }
}

/** What came of one square, and the way to watch that crash with all particles. */
@Composable
private fun CellDetails(cell: LabCell, result: LabResult?, screen: Screen) {
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Txt("${angleText(cell.angleDeg)} at ${fixed(cell.velocity, 2)}× escape speed", size = 13.sp, weight = FontWeight.SemiBold)
            Txt(result?.let(::resultText) ?: "Not run yet", size = 12.sp, color = Ink.soft)
        }
        ReplaceButton(
            "Open in Setup", screen,
            {
                screen.actions.openLabCell(cell)
                screen.memory.openSetup()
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

/** START, STOP, and why it does not go on. */
@Composable
private fun Control(lab: LabState, screen: Screen) {
    val running = lab.running
    val power = lab.power
    if (running != null) {
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Txt(if (lab.waiting == null) "Now ${labText(lab)}" else labText(lab), size = 13.sp, color = if (lab.waiting == null) Ink.text else Ink.amber)
                Txt("${tally(lab, screen.state.params)} You can turn the screen off.", size = 11.sp, color = Ink.soft)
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
            Box(Modifier.size(22.dp).border(1.dp, if (agreed) Ink.amber else Ink.soft, Corner), contentAlignment = Alignment.Center) {
                if (agreed) Spacer(Modifier.size(12.dp).background(Ink.amber))
            }
            Txt(
                "No charger connected. I know that running on battery will probably drain my phone overnight. " +
                    "The lab only stops at ${NightLab.RESERVE} %.",
                Modifier.weight(1f), size = 12.sp,
            )
        }
    }
    val start = { screen.actions.startLab(withoutCharger = agreed) }
    if (power != null && hold == null) {
        ReplaceButton("Start", screen, start, Modifier.fillMaxWidth(), ButtonKind.PRIMARY)
    } else {
        Button("Start", {}, Modifier.fillMaxWidth(), enabled = false)
    }
    Txt(
        when {
            hold == LabWait.BATTERY -> "The battery is below ${NightLab.RESERVE} %. Charge it first."
            hold == LabWait.CHARGER -> "Connect the charger, or tick the box."
            else -> "Runs crash after crash until you stop it, at 70 % of the usual load" +
                if (power?.plugged == true) ". It pauses while the charger is off." else "."
        },
        size = 11.sp, color = Ink.soft,
    )
    if (lab.crashes.isNotEmpty()) Txt(tally(lab, screen.state.params), size = 11.sp, color = Ink.soft)
}

/** How far this map is: "12 of 56 done, 4 min each." */
internal fun tally(lab: LabState, world: ImpactParams): String {
    val these = lab.crashes.filter { NightLab.sameWorld(it.params, world) }
    val cells = NightLab.map(these, world).size
    val done = if (these.size > NightLab.cells.size) "${these.size} crashes" else "$cells of ${NightLab.cells.size} done"
    if (these.isEmpty()) return "$done."
    val each = these.map { it.seconds }.average()
    return "$done, ${if (each < 90) "${fixed(each, 0)} s" else "${fixed(each / 60, 0)} min"} each."
}

/** The settings that a map is for. */
internal fun worldText(p: ImpactParams): String = buildList {
    add("Theia ${shareText(p.massRatio)}")
    add("iron ${shareText(p.coreFraction)}")
    if (p.earthSpin != 0f) add("Earth's day ${dayText(p.earthSpin)}")
    if (p.theiaSpin != 0f) add("Theia's day ${dayText(p.theiaSpin)}")
    add("cooling ${coolingValue(p.coolingBoost)}")
}.joinToString(", ")
