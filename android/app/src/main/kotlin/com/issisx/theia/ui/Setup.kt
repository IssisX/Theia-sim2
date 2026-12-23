package com.issisx.theia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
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
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.AimPlane
import com.issisx.theia.model.AimTool
import com.issisx.theia.model.ApproachPreview
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.PRESETS
import com.issisx.theia.model.Preset
import com.issisx.theia.model.SimActions
import kotlin.random.Random

/** The staged parameters, editable. */
@Composable
internal fun SetupPanel(screen: Screen) {
    val state = screen.state
    val params = state.params
    val preview = state.preview
    val actions = screen.actions
    val custom = params.custom != null
    // The slingshot overrides both; moving either slider takes over from it.
    val angle = if (custom) preview.impactAngleDeg else params.angleDeg
    val speed = if (custom) preview.impactSpeedRatio else params.velocity

    Presets(params, actions)
    Column {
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
        Parameter("Cooling", coolingValue(params.coolingBoost), "Cooling, times the real rate", COOLING_SCALE, params.coolingBoost) {
            actions.setParams(params.copy(coolingBoost = it))
        }
    }
    Preview(preview)
    Switch("Slingshot", state.aiming, {
        actions.setAiming(it)
        // The picture has to be in reach to aim on it.
        if (it) screen.memory.panel = Panel.NONE
    })
    Seed(params, actions)
}

private fun matches(preset: Preset, p: ImpactParams): Boolean {
    val q = preset.params
    return p.custom == null && p.angleDeg == q.angleDeg && p.velocity == q.velocity &&
        p.massRatio == q.massRatio && p.coreFraction == q.coreFraction && p.coolingBoost == q.coolingBoost
}

@Composable
private fun Presets(params: ImpactParams, actions: SimActions) {
    FitGrid(3, Modifier.fillMaxWidth()) {
        for (preset in PRESETS) {
            Chip(
                preset.name, matches(preset, params),
                // The seed and particle count are the user's own, not part of a scenario.
                { actions.setParams(preset.params.copy(seed = params.seed, particles = params.particles)) },
                role = Role.Button,
            )
        }
    }
}

/** What the staged approach leads to, updated as the sliders move. */
@Composable
private fun Preview(preview: ApproachPreview) {
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        if (preview.hits) Reading("Hits at", "${fixed(preview.impactSpeedKms, 1)} km/s", Modifier.weight(1f))
        else Reading("Misses by", "${fixed(preview.missDistance, 1)} R⊕", Modifier.weight(1f), Ink.red)
        Reading("Off center", fixed(preview.impactParameter, 2), Modifier.weight(1f))
        Reading("Spin vs today", "${fixed(preview.angularMomentum, 2)}×", Modifier.weight(1f))
    }
}

/** A slider with − and + for exact values. */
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
    LabeledSlider(
        label, text, name, scale.fraction(value),
        onChange = {
            val next = scale.value(it)
            // A slider set by the slingshot is taken over by any touch.
            if (next != value || muted) onChange(next)
        },
        muted = muted,
        before = {
            IconButton(Glyph.MINUS, "Lower $name", { onChange(scale.step(value, -1)) }, enabled = scale.canStep(value, -1), outlined = false)
        },
        after = {
            IconButton(Glyph.PLUS, "Raise $name", { onChange(scale.step(value, 1)) }, enabled = scale.canStep(value, 1), outlined = false)
        },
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
    Row(horizontalArrangement = Arrangement.spacedBy(4.dp), verticalAlignment = Alignment.CenterVertically) {
        Txt("Seed", Modifier.width(72.dp), weight = FontWeight.Medium)
        Box(
            Modifier
                .weight(1f)
                .height(Touch)
                .background(Ink.black, Corner)
                .border(1.dp, Ink.edge, Corner)
                .padding(horizontal = 10.dp),
            contentAlignment = Alignment.CenterStart,
        ) {
            BasicTextField(
                value = draft ?: params.seed.toString(),
                onValueChange = { typed ->
                    val digits = typed.filter { it.isDigit() }.take(12)
                    draft = digits
                    digits.toLongOrNull()?.let { if (it != params.seed) actions.setParams(params.copy(seed = it)) }
                },
                singleLine = true,
                textStyle = TextStyle(color = Ink.text, fontSize = 15.sp, fontFamily = LocalFonts.current.mono),
                cursorBrush = SolidColor(Ink.amber),
                keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number, imeAction = ImeAction.Done),
                keyboardActions = KeyboardActions(onDone = { focus.clearFocus() }),
                modifier = Modifier
                    .fillMaxWidth()
                    .semantics { contentDescription = "Seed" }
                    .onFocusChanged { if (!it.isFocused) draft = null },
            )
        }
        IconButton(Glyph.DICE, "New random seed", {
            focus.clearFocus()
            draft = null
            actions.setParams(params.copy(seed = Random.nextLong(1000, 10_000)))
        })
    }
}

/** The parameters of a run that exists: shown, not editable. */
@Composable
internal fun LockedParams(
    params: ImpactParams,
    preview: ApproachPreview,
    branchedAtHours: Double,
    modifier: Modifier = Modifier,
) {
    val custom = params.custom != null
    val rows = buildList {
        add("Angle" to angleText(if (custom) preview.impactAngleDeg else params.angleDeg))
        add("Speed" to "${fixed(if (custom) preview.impactSpeedRatio else params.velocity, 2)}×")
        if (preview.hits) add("Hits at" to "${fixed(preview.impactSpeedKms, 1)} km/s")
        if (custom) add("Aimed with" to "slingshot")
        add("Theia's mass" to shareText(params.massRatio))
        add("Iron core" to shareText(params.coreFraction))
        add("Cooling" to coolingValue(params.coolingBoost))
        add("Seed" to params.seed.toString())
        if (branchedAtHours >= 0) add("Branched at" to formatHours(branchedAtHours))
    }
    Column(modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Heading("This run")
        ChoiceGrid(rows, 3, gap = 8.dp) { (label, value), cell -> Reading(label, value, cell) }
    }
}
