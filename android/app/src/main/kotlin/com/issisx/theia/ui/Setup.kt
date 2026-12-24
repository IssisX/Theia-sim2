package com.issisx.theia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.AimPlane
import com.issisx.theia.model.AimTool
import com.issisx.theia.model.ApproachPreview
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.PRESETS
import com.issisx.theia.model.Preset
import com.issisx.theia.model.RunMode
import com.issisx.theia.model.SimActions
import com.issisx.theia.model.SimUiState
import kotlin.random.Random

/** The course and the planets: editable before launch, read-only once a run exists. */
@Composable
internal fun SetupPage(screen: Screen, wide: Boolean) {
    if (screen.state.telemetry.mode == RunMode.STAGED) {
        StagedSetup(screen, wide)
    } else {
        ReplaceButton("New setup", screen, screen.actions::reset, Modifier.fillMaxWidth())
        LockedParams(screen.state, if (wide) 5 else 3)
    }
}

@Composable
private fun StagedSetup(screen: Screen, wide: Boolean) {
    val state = screen.state
    val params = state.params
    val preview = state.preview
    val actions = screen.actions
    val custom = params.custom != null
    // The slingshot overrides both; moving either slider takes over from it.
    val angle = if (custom) preview.impactAngleDeg else params.angleDeg
    val speed = if (custom) preview.impactSpeedRatio else params.velocity

    // Half folded, they stand next to the menu.
    if (!screen.tabletop) Starts(screen)
    FitGrid(if (wide) 3 else 2, Modifier.fillMaxWidth()) {
        Parameter("Angle", angleText(angle), "Impact angle", ANGLE_SCALE, angle, custom) {
            actions.setParams(params.copy(angleDeg = it, velocity = VELOCITY_SCALE.snap(speed), custom = null))
        }
        Parameter("Speed", "${fixed(speed, 2)}×", "Impact speed over escape speed", VELOCITY_SCALE, speed, custom) {
            actions.setParams(params.copy(velocity = it, angleDeg = ANGLE_SCALE.snap(angle), custom = null))
        }
        Parameter("Theia's mass", shareText(params.massRatio), "Theia's share of the mass", MASS_SCALE, params.massRatio) {
            actions.setParams(params.copy(massRatio = it))
        }
        Parameter("Iron core", shareText(params.coreFraction), "Iron core share", CORE_SCALE, params.coreFraction) {
            actions.setParams(params.copy(coreFraction = it))
        }
        Parameter("Earth's day", dayText(params.earthSpin), "Earth's spin before the impact", SPIN_SCALE, params.earthSpin) {
            actions.setParams(params.copy(earthSpin = it))
        }
        Parameter("Theia's day", dayText(params.theiaSpin), "Theia's spin before the impact", SPIN_SCALE, params.theiaSpin) {
            actions.setParams(params.copy(theiaSpin = it))
        }
        Parameter("Cooling", coolingValue(params.coolingBoost), "Cooling, times the real rate", COOLING_SCALE, params.coolingBoost) {
            actions.setParams(params.copy(coolingBoost = it))
        }
        Seed(params, actions)
        if (wide) Box(Modifier.height(Cell), contentAlignment = Alignment.CenterStart) { Meeting(preview, "\n") }
    }
    if (!wide) Meeting(preview, ", ")
}

/** What the course and all spins add up to. */
@Composable
private fun Meeting(preview: ApproachPreview, between: String) = Txt(
    if (preview.hits) "Off center ${fixed(preview.impactParameter, 2)}${between}spin ${fixed(preview.angularMomentum, 2)}× today's"
    else "Misses by ${fixed(preview.missDistance, 1)} R⊕",
    Modifier.padding(horizontal = 4.dp), size = 11.sp, color = if (preview.hits) Ink.soft else Ink.red, maxLines = 2,
)

private fun matches(preset: Preset, p: ImpactParams): Boolean {
    val q = preset.params
    return p.custom == null && p.angleDeg == q.angleDeg && p.velocity == q.velocity &&
        p.massRatio == q.massRatio && p.coreFraction == q.coreFraction && p.coolingBoost == q.coolingBoost &&
        p.earthSpin == q.earthSpin && p.theiaSpin == q.theiaSpin
}

/** Ready-made courses, and the slingshot for one's own. */
@Composable
internal fun Starts(screen: Screen) {
    val state = screen.state
    val params = state.params
    FitGrid(6, Modifier.fillMaxWidth()) {
        for (preset in PRESETS) {
            Chip(
                preset.name, matches(preset, params),
                // The seed and particle count are the user's own, not part of a scenario.
                { screen.actions.setParams(preset.params.copy(seed = params.seed, particles = params.particles)) },
                role = Role.Button,
            )
        }
        Chip("Slingshot", state.aiming || params.custom != null, {
            screen.actions.setAiming(!state.aiming)
            // The picture has to be in reach to aim on it.
            if (!state.aiming) screen.memory.panel = Panel.NONE
        }, role = Role.Button)
    }
}

/** A slider that a tap on either half moves by one exact step. */
@Composable
private fun Parameter(
    label: String,
    text: String,
    name: String,
    scale: Scale,
    value: Float,
    muted: Boolean = false,
    onChange: (Float) -> Unit,
) {
    ValueBar(
        label, text, name, scale.fraction(value),
        onChange = {
            val next = scale.value(it)
            // A slider set by the slingshot is taken over by any touch.
            if (next != value || muted) onChange(next)
        },
        muted = muted,
        canStep = { scale.canStep(value, it) },
        onStep = { onChange(scale.step(value, it)) },
    )
}

internal fun aimInstruction(tool: AimTool): String = when (tool) {
    AimTool.PULL -> "Pull back from Theia, then let go."
    AimTool.MOVE -> "Drag Theia to a new place."
}

@Composable
internal fun AimChoices(tool: AimTool, plane: AimPlane, actions: SimActions) {
    FitGrid(4, Modifier.fillMaxWidth()) {
        Chip("Pull", tool == AimTool.PULL, { actions.setAimTool(AimTool.PULL) }, role = Role.RadioButton)
        Chip("Move", tool == AimTool.MOVE, { actions.setAimTool(AimTool.MOVE) }, role = Role.RadioButton)
        Chip("Orbit plane", plane == AimPlane.ORBITAL, { actions.setAimPlane(AimPlane.ORBITAL) }, role = Role.RadioButton)
        Chip("Screen plane", plane == AimPlane.SCREEN, { actions.setAimPlane(AimPlane.SCREEN) }, role = Role.RadioButton)
    }
}

@Composable
private fun Seed(params: ImpactParams, actions: SimActions) {
    val focus = LocalFocusManager.current
    // While being typed the field may be empty or partial; otherwise it shows the real seed.
    var draft by remember { mutableStateOf<String?>(null) }
    Row(
        Modifier.height(Cell).background(Ink.black, Corner).border(1.dp, Ink.edge, Corner),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        BasicTextField(
            value = draft ?: params.seed.toString(),
            onValueChange = { typed ->
                val digits = typed.filter { it.isDigit() }.take(12)
                draft = digits
                digits.toLongOrNull()?.let { if (it != params.seed) actions.setParams(params.copy(seed = it)) }
            },
            singleLine = true,
            textStyle = TextStyle(color = Ink.text, fontSize = 13.sp, fontFamily = LocalFonts.current.mono, textAlign = TextAlign.End),
            cursorBrush = SolidColor(Ink.amber),
            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number, imeAction = ImeAction.Done),
            keyboardActions = KeyboardActions(onDone = { focus.clearFocus() }),
            // The label and the whole height take the tap, not only the line of digits.
            decorationBox = { field ->
                Row(Modifier.height(Cell).padding(start = 10.dp), verticalAlignment = Alignment.CenterVertically) {
                    Txt("Seed", size = 11.sp, color = Ink.soft)
                    Box(Modifier.weight(1f), contentAlignment = Alignment.CenterEnd) { field() }
                }
            },
            modifier = Modifier
                .weight(1f)
                .semantics { contentDescription = "Random seed" }
                .onFocusChanged { if (!it.isFocused) draft = null },
        )
        IconButton(Glyph.DICE, "New random seed", {
            focus.clearFocus()
            draft = null
            actions.setParams(params.copy(seed = Random.nextLong(1000, 10_000)))
        }, outlined = false, width = Cell, height = Cell)
    }
}

/** The parameters of a run that exists: shown, not editable. */
@Composable
private fun LockedParams(state: SimUiState, columns: Int) {
    val params = state.params
    val preview = state.preview
    val branchedAtHours = state.telemetry.branchedAtHours
    val custom = params.custom != null
    val rows = buildList {
        add("Angle" to angleText(if (custom) preview.impactAngleDeg else params.angleDeg))
        add("Speed" to "${fixed(if (custom) preview.impactSpeedRatio else params.velocity, 2)}×")
        if (preview.hits) add("Hits at" to "${fixed(preview.impactSpeedKms, 1)} km/s")
        if (custom) add("Aimed with" to "slingshot")
        add("Theia's mass" to shareText(params.massRatio))
        add("Iron core" to shareText(params.coreFraction))
        if (params.earthSpin != 0f || params.theiaSpin != 0f) {
            add("Earth's day" to dayText(params.earthSpin))
            add("Theia's day" to dayText(params.theiaSpin))
        }
        add("Cooling" to coolingValue(params.coolingBoost))
        add("Seed" to params.seed.toString())
        if (branchedAtHours >= 0) add("Branched at" to formatHours(branchedAtHours))
    }
    ChoiceGrid(rows, columnsForWords(columns)) { (label, value), cell -> Reading(label, value, cell) }
}
