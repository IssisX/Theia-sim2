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
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.AimPlane
import com.issisx.theia.model.AimTool
import com.issisx.theia.model.ApproachPreview
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.Kind
import com.issisx.theia.model.MoonZone
import com.issisx.theia.model.ShockShare
import com.issisx.theia.model.kind
import com.issisx.theia.model.moonZone
import com.issisx.theia.model.noRangeBecause
import com.issisx.theia.model.ready
import kotlin.random.Random

/** A number of the start: a slider, and one exact step per tap on either half of it. */
internal class Setting(
    /** The line it stands in, if it is not one of the two large ones. */
    val item: Item?,
    val label: String,
    val text: String,
    /** Its full name, for screen readers. */
    val name: String,
    val scale: Scale,
    val value: Float,
    val muted: Boolean = false,
    val set: (Float) -> Unit,
)

internal fun settings(screen: Screen): List<Setting> {
    val params = screen.state.params
    // In the sandbox each body has its own at its name.
    if (params.scene) return if (screen.state.kind == Kind.STARS) sceneSettings(screen) else emptyList()
    val preview = screen.state.preview
    val set = screen.actions::setParams
    val custom = params.custom != null
    // Short enough for two of them in a row.
    val (big, little) = if (params.small) "Big" to "Little" else params.target to params.impactor
    // The slingshot overrides both; moving either slider takes over from it.
    val angle = if (custom) preview.impactAngleDeg else params.angleDeg
    val speed = if (custom) preview.impactSpeedRatio else params.velocity
    return listOf(
        Setting(null, "Angle", angleText(angle), "Impact angle", ANGLE_SCALE, angle, custom) {
            set(params.copy(angleDeg = it, velocity = VELOCITY_SCALE.snap(speed), custom = null))
        },
        Setting(null, "Speed", "${fixed(speed, 2)}×", "Impact speed over escape speed", VELOCITY_SCALE, speed, custom) {
            set(params.copy(velocity = it, angleDeg = ANGLE_SCALE.snap(angle), custom = null))
        },
        Setting(Item.MASS, "$little's mass", shareText(params.massRatio), "${params.impactor}'s share of the mass", MASS_SCALE, params.massRatio) {
            set(params.copy(massRatio = it))
        },
        Setting(Item.CORE, "Iron core", shareText(params.coreFraction), "Iron core share", CORE_SCALE, params.coreFraction) {
            set(params.copy(coreFraction = it))
        },
        Setting(Item.EARTH_SPIN, "$big's day", dayText(params.earthSpin), "${params.target}'s spin before the impact", SPIN_SCALE, params.earthSpin) {
            set(params.copy(earthSpin = it))
        },
        Setting(Item.THEIA_SPIN, "$little's day", dayText(params.theiaSpin), "${params.impactor}'s spin before the impact", SPIN_SCALE, params.theiaSpin) {
            set(params.copy(theiaSpin = it))
        },
        Setting(Item.COOLING, "Cooling", coolingValue(params.coolingBoost), "Cooling, times the real rate", COOLING_SCALE, params.coolingBoost) {
            set(params.copy(coolingBoost = it))
        },
    )
}

/** How Theia hits: where a moon forms is marked on both sliders. */
@Composable
internal fun Hit(screen: Screen) {
    val params = screen.state.params
    val p = screen.state.preview
    val (angle, speed) = settings(screen)
    val zone = moonZone(params)
    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
        Row(Modifier.padding(top = if (screen.low) 0.dp else 4.dp), verticalAlignment = Alignment.CenterVertically) {
            Title("Change it", Modifier.weight(1f))
            Button("Aim by hand", { screen.actions.setAiming(true) }, height = 28.dp)
        }
        Dial(screen, "Angle", if (p.hits) angle.text else "Misses", "", if (p.hits) Ink.text else Ink.red) {
            Parameter(angle, it, bare = true, height = if (screen.low) 30.dp else 34.dp, knob = 9.dp, zone = zone?.anglesAt(speed.value))
        }
        val hitting = meets(p)
        Dial(screen, "Speed", if (hitting) mph(p.impactSpeedKms * MPH_PER_KMS) else speed.text, if (hitting) "mph" else "") {
            Parameter(speed, it, bare = true, height = if (screen.low) 30.dp else 34.dp, knob = 9.dp, zone = zone?.speedsAt(angle.value))
        }
        MoonMark(params, zone, p.hits && zone?.holds(angle.value, speed.value) == true)
    }
}

/** What the marks on the two sliders are for, and whether both knobs are in them. */
@Composable
private fun MoonMark(params: ImpactParams, zone: MoonZone?, inside: Boolean) {
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        if (zone != null) {
            Box(Modifier.size(18.dp, 10.dp).background(Ink.moon.copy(alpha = if (inside) 0.8f else 0.22f), CircleShape).border(1.dp, Ink.moon, CircleShape))
        }
        val text = when {
            zone == null -> noRangeBecause(params).orEmpty()
            inside -> "Both in the Moon range"
            else -> "Moon range: both knobs in here"
        }
        Txt(text, size = 11.sp, color = if (inside) Ink.moon else Ink.soft, maxLines = 1, shadow = true)
    }
}

/** A value beside its name, and its slider under them, or beside them where height is short. */
@Composable
internal fun Dial(screen: Screen, label: String, value: String, unit: String, color: Color = Ink.text, control: @Composable (Modifier) -> Unit) {
    val words: @Composable (Modifier) -> Unit = { modifier ->
        Row(modifier, verticalAlignment = Alignment.Bottom, horizontalArrangement = Arrangement.spacedBy(5.dp)) {
            Txt(label, Modifier.weight(1f).padding(bottom = 3.dp), size = 13.sp, color = Ink.soft, maxLines = 1, shadow = true)
            Txt(value, size = if (screen.low) 20.sp else 22.sp, color = color, weight = FontWeight.SemiBold, maxLines = 1, shadow = true)
            if (unit.isNotEmpty()) Txt(unit, Modifier.padding(bottom = 3.dp), size = 12.sp, color = Ink.soft, maxLines = 1, shadow = true)
        }
    }
    if (screen.low) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            words(Modifier.width(152.dp.forWords))
            control(Modifier.weight(1f))
        }
    } else {
        Column {
            words(Modifier.fillMaxWidth())
            control(Modifier.fillMaxWidth())
        }
    }
}

/** What both planets are made of, if they are as big as Earth and Theia. It cannot change under way, so it is here and not with the looks. */
@Composable
internal fun Rock(screen: Screen) {
    val params = screen.state.params
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        Tick("Real rock", params.realRock, { screen.actions.setParams(params.copy(realRock = !params.realRock)) })
        Txt("Melts and boils", size = 11.sp, color = Ink.soft, maxLines = 1, shadow = true)
    }
}

/** Everything else about the start, a line each. */
@Composable
internal fun setupLines(screen: Screen): List<Opening> =
    (if (screen.state.params.scene) emptyList() else listOf(Opening(Item.WORLDS, "Worlds", worldsText(screen.state.params)) { Worlds(screen) })) +
        settings(screen).drop(2).map { Opening(it.item!!, it.label, it.text) { Parameter(it, Modifier.fillMaxWidth(), bare = true) } } +
        Opening(Item.SEED, "Seed", screen.state.params.seed.toString()) { Seed(screen, Modifier.fillMaxWidth()) }

/** Earth and Theia, or two that are so small that rock holds its shape. */
@Composable
private fun Worlds(screen: Screen) {
    val params = screen.state.params
    Column(verticalArrangement = Arrangement.spacedBy(3.dp)) {
        Segments(2, Modifier.fillMaxWidth()) {
            Segment("Earth size", !params.small, { screen.actions.setParams(params.copy(small = false)) })
            Segment("Small, cold", params.small, { screen.actions.setParams(params.copy(small = true)) })
        }
        Txt("Small: like Pluto. Their rock does not flow, it breaks.", size = 11.sp, color = Ink.soft, shadow = true)
    }
}

/** How a run that exists has begun: to be read, not to be changed. */
@Composable
internal fun RunSetup(screen: Screen) {
    val state = screen.state
    val params = state.params
    val branchedAt = state.telemetry.branchedAtHours
    Facts(
        screen,
        buildList {
            if (params.small) add(Stat("Worlds", worldsText(params)))
            for (s in settings(screen)) if (s.scale !== SPIN_SCALE || s.value != 0f) add(Stat(s.label, s.text))
            if (params.scene) {
                if (state.kind == Kind.SANDBOX) params.bodies.forEachIndexed { i, body -> add(Stat(partName(state, i), weightText(body))) }
                state.preview.meeting?.let { add(Stat(if (it.touch) "Hits at" else "Passes at", speedText(it.speedKms.toFloat()))) }
            } else if (state.preview.hits) add(Stat("Hits at", speedText(state.preview.impactSpeedKms)))
            add(Stat("Seed", params.seed.toString()))
            state.telemetry.shockShare.let { if (it != ShockShare.NONE) add(Stat("Shock engine", shockShareText(it))) }
            if (params.realRock && !params.small && !params.scene) add(Stat("Rock", rockText(params)))
            if (branchedAt >= 0) add(Stat("Branched at", formatHours(branchedAt)))
            if (params.custom != null) add(Stat("Aimed", "by hand"))
        },
    )
}

/** The start of the run on screen in a few signs. */
internal fun crashText(screen: Screen): String {
    val params = screen.state.params
    if (params.scene) return params.ready?.name ?: sceneText(params.bodies)
    val name = params.ready?.takeIf { !screen.low }?.name ?: return settings(screen).let { "${it[0].text}, ${it[1].text}" }
    return if (params.small) "Small worlds, ${name.lowercase()}" else name
}

/** Whether Theia hits. At first the planets are not there yet. */
internal fun meets(preview: ApproachPreview) = preview.hits && preview.impactSpeedKms != 0f

/** What the course and all spins add up to. */
internal fun meetingText(preview: ApproachPreview, small: Boolean = false) =
    "Off center ${fixed(preview.impactParameter, 2)}" + if (small) "" else ", spin ${fixed(preview.angularMomentum, 2)}× today's"

@Composable
internal fun Parameter(setting: Setting, modifier: Modifier = Modifier, bare: Boolean = false, height: Dp = Cell, knob: Dp = 5.dp,
    zone: ClosedFloatingPointRange<Float>? = null) = setting.run {
    ValueBar(
        label, text, name, scale.fraction(value),
        onChange = {
            val next = scale.value(it)
            // A slider set by the slingshot is taken over by any touch.
            if (next != value || muted) set(next)
        },
        modifier = modifier,
        muted = muted,
        height = height,
        bare = bare,
        knob = knob,
        zone = zone?.let { scale.fraction(it.start)..scale.fraction(it.endInclusive) },
        canStep = { scale.canStep(value, it) },
        onStep = { set(scale.step(value, it)) },
    )
}

internal fun aimInstruction(tool: AimTool, small: Boolean = false): String {
    val impactor = if (small) "the little world" else "Theia"
    return when (tool) {
        AimTool.PULL -> "Pull back from $impactor, then let go."
        AimTool.MOVE -> "Drag $impactor to a new place."
    }
}

/** While Theia is aimed by hand: what to do on the picture, how, and the way out. */
@Composable
internal fun AimPage(screen: Screen) {
    val (tool, plane) = screen.state.run { aimTool to aimPlane }
    val actions = screen.actions
    Txt(aimInstruction(tool, screen.state.params.small), size = 16.sp, weight = FontWeight.SemiBold, shadow = true)
    Segments(2, Modifier.fillMaxWidth()) {
        Segment("Pull", tool == AimTool.PULL, { actions.setAimTool(AimTool.PULL) })
        Segment("Move", tool == AimTool.MOVE, { actions.setAimTool(AimTool.MOVE) })
    }
    Segments(2, Modifier.fillMaxWidth()) {
        Segment("Orbit plane", plane == AimPlane.ORBITAL, { actions.setAimPlane(AimPlane.ORBITAL) })
        Segment("Screen plane", plane == AimPlane.SCREEN, { actions.setAimPlane(AimPlane.SCREEN) })
    }
    Button("Done", { actions.setAiming(false) }, Modifier.fillMaxWidth(), height = Touch, size = 15.sp)
}

@Composable
internal fun Seed(screen: Screen, modifier: Modifier = Modifier) {
    val params = screen.state.params
    val actions = screen.actions
    val focus = LocalFocusManager.current
    // While being typed the field may be empty or partial; otherwise it shows the real seed.
    var draft by remember { mutableStateOf<String?>(null) }
    Row(
        modifier.height(Cell).background(Ink.black, Corner).border(1.dp, Ink.edge, Corner),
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
