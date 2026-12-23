package com.issisx.theia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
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
internal fun SetupPanel(
    params: ImpactParams,
    preview: ApproachPreview,
    aiming: Boolean,
    aimTool: AimTool,
    aimPlane: AimPlane,
    actions: SimActions,
    modifier: Modifier = Modifier,
    onSlingshot: (Boolean) -> Unit = {},
) {
    val custom = params.custom != null
    BoxWithConstraints(modifier.fillMaxWidth()) {
        val wide = maxWidth >= 300.dp
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            Presets(params, actions, if (wide) 3 else 2)
            Preview(preview, wide)

            val angle = if (custom) preview.impactAngleDeg else params.angleDeg
            val speed = if (custom) preview.impactSpeedRatio else params.velocity
            Parameter(
                title = "Impact angle ${angleText(angle)}",
                hint = if (custom) "From the slingshot. Move to set it here instead." else "0 is head-on and 90 is grazing",
                name = "Impact angle",
                scale = ANGLE_SCALE,
                value = angle,
                muted = custom,
            ) { actions.setParams(params.copy(angleDeg = it, velocity = VELOCITY_SCALE.snap(speed), custom = null)) }
            Parameter(
                title = "Speed ${speedText(speed, if (preview.hits) preview.impactSpeedKms else 0f)}",
                hint = if (custom) "From the slingshot. Move to set it here instead." else "1 is a fall from rest far away",
                name = "Impact speed",
                scale = VELOCITY_SCALE,
                value = speed,
                muted = custom,
            ) { actions.setParams(params.copy(velocity = it, angleDeg = ANGLE_SCALE.snap(angle), custom = null)) }
            Parameter(massRatioText(params.massRatio), "Mars would be about 10 %", "Theia mass share", MASS_SCALE, params.massRatio) {
                actions.setParams(params.copy(massRatio = it))
            }
            Parameter(coreText(params.coreFraction), "Share of each body that is iron", "Iron core share", CORE_SCALE, params.coreFraction) {
                actions.setParams(params.copy(coreFraction = it))
            }
            Parameter(coolingText(params.coolingBoost), "Heat loss, times the real rate", "Cooling rate", COOLING_SCALE, params.coolingBoost) {
                actions.setParams(params.copy(coolingBoost = it))
            }

            Hairline()
            Slingshot(aiming, aimTool, aimPlane, actions, onSlingshot)
            Hairline()
            Seed(params, actions)
            Heading("Particles", trailing = "More is finer and slower")
            FitGrid(if (wide) 6 else 3, Modifier.fillMaxWidth()) {
                for (count in ImpactParams.PARTICLE_CHOICES) {
                    Chip(
                        particleLabel(count), params.particles == count,
                        { actions.setParams(params.copy(particles = count)) },
                        mono = count != 0, role = Role.RadioButton,
                    )
                }
            }
            Txt("The Moon's mass settles from 16k up. Below that it is a rough guide.", size = 11.sp, color = Ink.soft)
        }
    }
}

private fun matches(preset: Preset, p: ImpactParams): Boolean {
    val q = preset.params
    return p.custom == null && p.angleDeg == q.angleDeg && p.velocity == q.velocity &&
        p.massRatio == q.massRatio && p.coreFraction == q.coreFraction && p.coolingBoost == q.coolingBoost
}

@Composable
private fun Presets(params: ImpactParams, actions: SimActions, columns: Int) {
    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Heading("Presets")
        FitGrid(columns, Modifier.fillMaxWidth()) {
            for (preset in PRESETS) {
                Chip(
                    preset.name, matches(preset, params),
                    // The seed and particle count are the user's own, not part of a scenario.
                    { actions.setParams(preset.params.copy(seed = params.seed, particles = params.particles)) },
                    role = Role.Button,
                )
            }
        }
        val current = PRESETS.firstOrNull { matches(it, params) }
        Txt(current?.summary ?: "Your own settings", size = 11.sp, color = Ink.soft)
    }
}

/** What the staged approach leads to, updated as the sliders move. */
@Composable
private fun Preview(preview: ApproachPreview, wide: Boolean) {
    Column(Modifier.fillMaxWidth().panel(Ink.black).padding(8.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
        if (!preview.hits) {
            Txt("Misses by ${fixed(preview.missDistance, 1)} R⊕", size = 14.sp, color = Ink.red, weight = FontWeight.SemiBold)
        }
        val cells = listOf(
            "Impact speed" to if (preview.hits) "${fixed(preview.impactSpeedKms, 1)} km/s" else "—",
            "Offset b" to fixed(preview.impactParameter, 2),
            "Spin vs today" to "${fixed(preview.angularMomentum, 2)}×",
        )
        if (wide) {
            Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                for ((label, value) in cells) {
                    Column(Modifier.weight(1f)) {
                        Txt(label, size = 11.sp, color = Ink.soft, maxLines = 1)
                        Txt(value, size = 15.sp, weight = FontWeight.Medium, maxLines = 1)
                    }
                }
            }
        } else {
            for ((label, value) in cells) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Txt(label, Modifier.weight(1f), size = 12.sp, color = Ink.soft, maxLines = 1)
                    Txt(value, size = 14.sp, weight = FontWeight.Medium, maxLines = 1)
                }
            }
        }
        Txt(
            "b: sideways offset in contact distances. Spin: angular momentum over today's Earth-Moon.",
            size = 11.sp, color = Ink.soft,
        )
    }
}

/** A slider with − and + for exact values. */
@Composable
private fun Parameter(
    title: String,
    hint: String,
    name: String,
    scale: Scale,
    value: Float,
    muted: Boolean = false,
    onChange: (Float) -> Unit,
) {
    Column {
        Txt(title, size = 13.sp, weight = FontWeight.Medium)
        Txt(hint, size = 11.sp, color = Ink.soft)
        Row(Modifier.fillMaxWidth().padding(top = 2.dp), verticalAlignment = Alignment.CenterVertically) {
            IconButton(
                Glyph.MINUS, "Lower $name", { onChange(scale.step(value, -1)) },
                enabled = scale.canStep(value, -1),
            )
            Slider(
                fraction = scale.fraction(value),
                description = name,
                valueText = title,
                onChange = {
                    val next = scale.value(it)
                    // A slider set by the slingshot is taken over by any touch.
                    if (next != value || muted) onChange(next)
                },
                modifier = Modifier.weight(1f),
                muted = muted,
            )
            IconButton(
                Glyph.PLUS, "Raise $name", { onChange(scale.step(value, 1)) },
                enabled = scale.canStep(value, 1),
            )
        }
    }
}

internal fun aimInstruction(tool: AimTool, plane: AimPlane): String {
    val action = when (tool) {
        AimTool.PULL -> "Pull back from Theia on the picture and let go to set its speed"
        AimTool.MOVE -> "Drag Theia on the picture to a new starting place"
    }
    val where = when (plane) {
        AimPlane.ORBITAL -> "in the orbit plane."
        AimPlane.SCREEN -> "as seen on screen."
    }
    return "$action, $where"
}

@Composable
internal fun AimChoices(tool: AimTool, plane: AimPlane, actions: SimActions) {
    FitGrid(2, Modifier.fillMaxWidth()) {
        Chip("Pull to aim", tool == AimTool.PULL, { actions.setAimTool(AimTool.PULL) }, role = Role.RadioButton)
        Chip("Move Theia", tool == AimTool.MOVE, { actions.setAimTool(AimTool.MOVE) }, role = Role.RadioButton)
    }
    FitGrid(2, Modifier.fillMaxWidth()) {
        Chip("Orbital plane", plane == AimPlane.ORBITAL, { actions.setAimPlane(AimPlane.ORBITAL) }, role = Role.RadioButton)
        Chip("Screen plane", plane == AimPlane.SCREEN, { actions.setAimPlane(AimPlane.SCREEN) }, role = Role.RadioButton)
    }
}

@Composable
private fun Slingshot(aiming: Boolean, tool: AimTool, plane: AimPlane, actions: SimActions, onSlingshot: (Boolean) -> Unit) {
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Switch(
            "Slingshot", aiming,
            {
                actions.setAiming(it)
                onSlingshot(it)
            },
            note = "Aim Theia by hand on the picture",
        )
        if (aiming) {
            AimChoices(tool, plane, actions)
            Txt(aimInstruction(tool, plane), size = 12.sp, color = Ink.soft)
        }
    }
}

@Composable
private fun Seed(params: ImpactParams, actions: SimActions) {
    val focus = LocalFocusManager.current
    // While being typed the field may be empty or partial; otherwise it shows the real seed.
    var draft by remember { mutableStateOf<String?>(null) }
    Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Heading("Seed", trailing = "Varies the particle layout")
        Row(horizontalArrangement = Arrangement.spacedBy(4.dp), verticalAlignment = Alignment.CenterVertically) {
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
        add("Impact angle" to angleText(if (custom) preview.impactAngleDeg else params.angleDeg))
        add("Speed vs escape" to "${fixed(if (custom) preview.impactSpeedRatio else params.velocity, 2)}×")
        if (preview.hits) add("Impact speed" to "${fixed(preview.impactSpeedKms, 1)} km/s")
        if (custom) add("Aimed with" to "slingshot")
        add("Theia share of mass" to shareText(params.massRatio))
        add("Iron core" to shareText(params.coreFraction))
        add("Cooling" to if (params.coolingBoost <= 0f) "off" else "× ${formatCount(params.coolingBoost.toLong())}")
        add("Seed" to params.seed.toString())
        add("Particle choice" to if (params.particles == 0) "Auto" else formatCount(params.particles.toLong()))
        if (branchedAtHours >= 0) add("Branched at" to formatHours(branchedAtHours))
    }
    Column(modifier.fillMaxWidth()) {
        Heading("Settings of this run", trailing = "Read only")
        for ((label, value) in rows) {
            Row(Modifier.fillMaxWidth().padding(vertical = 5.dp), verticalAlignment = Alignment.CenterVertically) {
                Txt(label, size = 12.sp, color = Ink.soft, modifier = Modifier.weight(1f).padding(end = 8.dp))
                Txt(value, size = 12.sp)
            }
            Hairline()
        }
    }
}
