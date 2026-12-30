package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.ApproachPreview
import com.issisx.theia.model.BodyType
import com.issisx.theia.model.Encounter
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.Leaves
import com.issisx.theia.model.Pass
import com.issisx.theia.model.PlacedBody
import com.issisx.theia.model.SUN_IN_EARTHS
import com.issisx.theia.model.Swing
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.log10
import kotlin.math.sin

/** The numbers of a scene of two, first the two that decide what happens. None where there are more bodies than that. */
internal fun sceneSettings(screen: Screen): List<Setting> {
    val params = screen.state.params
    fun put(bodies: List<PlacedBody>) = screen.actions.setParams(params.copy(bodies = bodies))
    Pass.of(params.bodies)?.let { return passSettings(it, ::put) }
    Encounter.of(params.bodies)?.let { return hitSettings(it, screen.state.preview, ::put) }
    Swing.of(params.bodies)?.let { return galaxySettings(screen, it, ::put) }
    return emptyList()
}

private fun passSettings(placed: Pass, put: (List<PlacedBody>) -> Unit): List<Setting> {
    val star = placed.type == BodyType.STAR
    val near = if (star) NEAR_STAR_SCALE else NEAR_PLANET_SCALE
    // Places and speeds give back the numbers they were made from only nearly.
    val pass = placed.copy(closest = near.snap(placed.closest), speed = PASS_SPEED_SCALE.snap(placed.speed))
    val unit = if (star) 1.0 else SUN_IN_EARTHS  // light holes count in Earths
    val holes = if (star) HOLE_SCALE else LIGHT_HOLE_SCALE
    val sizes = if (star) STAR_SCALE else PLANET_SCALE
    return listOf(
        Setting(null, "Closest", "${short(pass.miles)} mi", "Distance between their middles at the nearest", near, pass.closest) {
            put(pass.copy(closest = it).bodies())
        },
        Setting(null, "Black hole", weightText(pass.hole * SUN_IN_EARTHS), "Mass of the black hole", holes, holes.powerOf(pass.hole * unit)) {
            put(pass.copy(hole = (massAt(it) / unit).toFloat()).bodies())
        },
        Setting(
            Item.FIRST, if (star) "Star" else "Planet", weightText(if (star) pass.mass * SUN_IN_EARTHS else pass.mass.toDouble(), star),
            if (star) "Mass of the star" else "Mass of the planet", sizes, sizes.powerOf(pass.mass.toDouble()),
        ) { put(pass.copy(mass = massAt(it).toFloat().coerceIn(sizes.masses)).bodies()) },
        Setting(Item.PUSH, "Start speed", "${fixed(pass.speed, 2)}×", "Speed at the start over escape speed", PASS_SPEED_SCALE, pass.speed) {
            put(pass.copy(speed = it).bodies())
        },
    )
}

private fun hitSettings(placed: Encounter, preview: ApproachPreview, put: (List<PlacedBody>) -> Unit): List<Setting> {
    val star = placed.type == BodyType.STAR
    val hit = placed.copy(angleDeg = ANGLE_SCALE.snap(placed.angleDeg), speed = HIT_SPEED_SCALE.snap(placed.speed))
    val sizes = if (star) STAR_SCALE else PLANET_SCALE
    val name = if (star) "Star" else "Planet"
    val meeting = preview.meeting?.takeIf { it.touch }
    fun mass(item: Item, number: Int, value: Float, set: (Float) -> Encounter) = Setting(
        item, "$name $number", weightText(if (star) value * SUN_IN_EARTHS else value.toDouble(), star), "Mass of ${name.lowercase()} $number", sizes,
        sizes.powerOf(value.toDouble()),
    ) { put(set(massAt(it).toFloat().coerceIn(sizes.masses)).bodies()) }
    return listOf(
        Setting(null, "Angle", angleText(hit.angleDeg), "Angle of the hit", ANGLE_SCALE, hit.angleDeg) { put(hit.copy(angleDeg = it).bodies()) },
        Setting(
            null, "Speed", if (meeting == null) "${fixed(hit.speed, 2)}×" else "${short(meeting.speedKms * MPH_PER_KMS)} mph",
            "Speed of the hit over escape speed", HIT_SPEED_SCALE, hit.speed,
        ) { put(hit.copy(speed = it).bodies()) },
        mass(Item.FIRST, 1, hit.mass) { hit.copy(mass = it) },
        mass(Item.SECOND, 2, hit.otherMass) { hit.copy(otherMass = it) },
    )
}

/** From the lightest to the heaviest on a scale of masses. */
internal val Scale.masses get() = massAt(range.start).toFloat()..massAt(range.endInclusive).toFloat()

/** How the two of a scene meet. Where a black hole tears the other one is marked on both sliders. */
@Composable
internal fun Meet(screen: Screen) {
    val (first, second) = sceneSettings(screen).ifEmpty { return }
    val pass = Pass.of(screen.state.params.bodies)
    val tearing = pass?.tearing
    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
        Row(Modifier.padding(top = if (screen.low) 0.dp else 4.dp), verticalAlignment = Alignment.CenterVertically) {
            Title("Change it", Modifier.weight(1f))
            if (!screen.state.params.galaxies) Button("Add bodies", { screen.actions.setUp(screen.state.params, sandbox = true) }, height = 28.dp)
        }
        for ((setting, zone) in listOf(first to tearing, second to if (tearing == null) null else tearingHoles(pass, second.scale))) {
            // Beside its slider there is no room for all of "Black hole 100,000 Suns".
            Dial(screen, if (screen.low) setting.label.removePrefix("Black ").replaceFirstChar { it.uppercase() } else setting.label, setting.text.substringBefore(' '), setting.text.substringAfter(' ', "")) {
                Parameter(setting, it, bare = true, height = if (screen.low) 30.dp else 34.dp, knob = 9.dp, zone = zone)
            }
        }
        if (pass != null) TearMark(pass)
    }
}

/** The holes that tear it when it comes as near as it does, as they stand on their slider. */
private fun tearingHoles(pass: Pass, scale: Scale): ClosedFloatingPointRange<Float> =
    scale.range.start..if (pass.type == BodyType.STAR) log10(pass.heaviest).coerceIn(scale.range) else scale.range.endInclusive

/** What the marks on the two sliders are for, and what becomes of the star as they are set. */
@Composable
private fun TearMark(pass: Pass) {
    val inside = pass.end == Pass.End.TORN
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        if (pass.tearing != null) {
            Box(Modifier.size(18.dp, 10.dp).background(Ink.moon.copy(alpha = if (inside) 0.8f else 0.22f), CircleShape).border(1.dp, Ink.moon, CircleShape))
        }
        val text = when {
            inside -> "Both in here: torn apart"
            pass.tearing == null -> "This hole is too big to tear it"
            else -> "Torn apart: both knobs in here"
        }
        Txt(text, size = 11.sp, color = if (inside) Ink.moon else Ink.soft, maxLines = 1, shadow = true)
    }
}

/** When and how the first two of a scene meet, or null while the engine has not worked it out. */
internal fun forecastText(preview: ApproachPreview, params: ImpactParams): String? {
    if (preview.topSpeedKms <= 0) return null
    if (params.galaxies) return galaxyForecast(preview, params)
    val meeting = preview.meeting ?: return "They never meet"
    return "${if (meeting.touch) "Hit" else "Nearest"} after ${formatHours(meeting.hours)} h, at ${short(meeting.speedKms * MPH_PER_KMS)} mph"
}

/** Says what a scene of the user's own is, in the few words that fit under its name. */
internal fun ownSceneText(bodies: List<PlacedBody>): String =
    Swing.of(bodies)?.let(::swingText) ?: Pass.of(bodies)?.let(::endText) ?: Encounter.of(bodies)?.let { "${sceneText(bodies)}, ${angleText(it.angleDeg)}" } ?: sceneText(bodies)

/** The bodies of a scene in one line, black holes with their glowing edge. Not to scale. */
@Composable
internal fun ScenePicture(bodies: List<PlacedBody>) = Canvas(Modifier.size(30.dp, 26.dp)) {
    val shown = bodies.sortedBy { it.x }.take(4)
    if (shown.isEmpty()) return@Canvas
    val wide = size.width / shown.size
    val most = minOf(wide * 0.42f, size.height * 0.36f)
    val heaviest = shown.filter { it.type != BodyType.HOLE }.maxOfOrNull { it.mass } ?: 1f
    shown.forEachIndexed { i, body ->
        val at = Offset(wide * (i + 0.5f), size.height * if (i % 2 == 0) 0.56f else 0.42f)
        body(body.type, at, most * if (body.type == BodyType.HOLE) 0.85f else share(body.mass / heaviest) * if (body.type == BodyType.PLANET) 0.75f else 1f)
    }
}

private fun share(of: Float) = Math.cbrt(of.toDouble()).toFloat().coerceIn(0.35f, 1f)

internal fun DrawScope.body(type: BodyType, at: Offset, r: Float) = when (type) {
    BodyType.HOLE -> hole(at, r)
    BodyType.STAR -> drawCircle(SUN, r, at)
    BodyType.PLANET -> drawCircle(PLANET, r, at)
    BodyType.GALAXY -> galaxy(at, r * 1.25f, if (at.x < size.width / 2) -25f else 35f)
}

private fun DrawScope.hole(at: Offset, r: Float) {
    drawCircle(Color.Black, r, at)
    drawCircle(SUN, r, at, style = Stroke(1.4.dp.toPx()))
}

/** What is left of a scene. Not to scale: it has to be told apart at a glance. */
internal fun DrawScope.sceneLeaves(leaves: Leaves) {
    val middle = Offset(size.width * 0.46f, size.height * 0.5f)
    val r = size.height * 0.2f
    val line = 1.5.dp.toPx()
    fun ring(color: Color, wide: Float, high: Float, width: Float, from: Float = 0f, sweep: Float = 360f, at: Offset = middle) =
        drawArc(color, from, sweep, false, at - Offset(r * wide, r * high), Size(2 * r * wide, 2 * r * high), style = Stroke(width, cap = StrokeCap.Round))
    fun away(from: Offset, angle: Float, near: Float, far: Float, color: Color, width: Float) {
        val a = angle * PI.toFloat() / 180
        val way = Offset(cos(a), -sin(a))
        drawLine(color, from + way * near, from + way * far, width, StrokeCap.Round)
    }
    when (leaves) {
        // A ring of gas around the hole, its near half in front.
        Leaves.SHREDDED -> rotate(-18f, middle) {
            ring(GAS, 2.2f, 0.95f, 2.6.dp.toPx())
            hole(middle, r)
            ring(SUN, 2.2f, 0.95f, 2.6.dp.toPx(), 10f, 160f)
        }
        // Past the hole and on, with a tail.
        Leaves.SHAVED -> {
            val at = Offset(size.width * 0.3f, size.height * 0.62f)
            hole(at, r * 1.05f)
            ring(GAS, 2.3f, 2.1f, line, -100f, 75f, at)
            drawCircle(SUN, r * 0.75f, Offset(size.width * 0.86f, size.height * 0.36f))
        }
        // One long bow of gas around a big hole.
        Leaves.STREAK -> {
            val at = Offset(size.width * 0.5f, size.height * 0.62f)
            hole(at, r * 1.25f)
            ring(GAS, 2.5f, 2.6f, 2.4.dp.toPx(), 190f, 175f, at)
            ring(SUN, 2.5f, 2.6f, 2.4.dp.toPx(), 235f, 70f, at)
        }
        Leaves.GULP -> {
            hole(Offset(size.width * 0.62f, size.height * 0.5f), r * 1.9f)
            drawCircle(SUN, r * 0.5f, Offset(size.width * 0.2f, size.height * 0.5f))
        }
        // The planet drawn out toward the hole.
        Leaves.PULLED -> {
            val at = Offset(size.width * 0.2f, size.height * 0.68f)
            drawLine(PLANET, at, Offset(size.width * 0.72f, size.height * 0.36f), 1.8.dp.toPx(), StrokeCap.Round)
            drawCircle(PLANET, r * 0.85f, Offset(size.width * 0.78f, size.height * 0.32f))
            hole(at, r * 0.62f)
        }
        Leaves.MERGED -> {
            drawCircle(GAS.copy(alpha = 0.45f), r * 2.1f, middle)
            drawCircle(SUN, r * 1.35f, middle)
        }
        Leaves.DANCE -> {
            drawCircle(SUN, r * 0.95f, middle + Offset(-r * 0.95f, r * 0.3f))
            drawCircle(SUN, r * 0.95f, middle + Offset(r * 0.95f, -r * 0.3f))
            ring(GAS, 2.3f, 1.9f, line, 100f, 75f)
            ring(GAS, 2.3f, 1.9f, line, 280f, 75f)
        }
        Leaves.EATEN -> {
            val at = Offset(size.width * 0.4f, size.height * 0.54f)
            drawCircle(SUN, r * 1.9f, at)
            drawCircle(GAS, r * 0.7f, at + Offset(r * 2.05f, -r * 1.05f))
        }
        Leaves.BLOWN -> for (k in 0..7) away(middle, 45f * k + 12f, r * 0.7f, r * (if (k % 2 == 0) 2.3f else 1.7f), if (k % 2 == 0) SUN else GAS, line)
        // Two holes, and a star on its way out.
        Leaves.GIANTS -> {
            val flung = Offset(size.width * 0.9f, size.height * 0.16f)
            away(flung, 212f, 0f, r * 2.4f, GAS, line)
            drawCircle(SUN, r * 0.42f, flung)
            hole(Offset(size.width * 0.24f, size.height * 0.62f), r * 0.95f)
            hole(Offset(size.width * 0.64f, size.height * 0.7f), r * 0.95f)
        }
        Leaves.ARCS -> {
            hole(middle, r * 0.85f)
            for (k in 0..5) ring(if (k % 2 == 0) SUN else GAS, 2.3f, 2.15f, 2.dp.toPx(), 60f * k + 6f, 36f)
        }
        // Two stars on one circle, each the wrong way for the other.
        Leaves.HEAD_ON -> {
            val at = Offset(size.width * 0.24f, size.height * 0.5f)
            hole(at, r * 0.95f)
            ring(GAS, 2.6f, 2.1f, line, -62f, 124f, at)
            for (up in listOf(-1, 1)) drawCircle(SUN, r * 0.62f, at + Offset(r * 1.95f, up * r * 1.35f))
            for (k in -1..1) away(at + Offset(r * 2.6f, 0f), 28f * k, r * 0.5f, r * 1.25f, SUN, line)
        }
        // The hole draws the star out, and its planets are left behind.
        Leaves.ROGUE -> {
            val at = Offset(size.width * 0.18f, size.height * 0.3f)
            val star = Offset(size.width * 0.58f, size.height * 0.62f)
            drawLine(GAS, at, star, 2.2.dp.toPx(), StrokeCap.Round)
            drawCircle(SUN, r * 0.85f, star)
            hole(at, r * 0.6f)
            for ((x, y) in listOf(0.92f to 0.3f, 0.94f to 0.84f, 0.3f to 0.92f)) drawCircle(PLANET, 1.6.dp.toPx(), Offset(size.width * x, size.height * y))
        }
        Leaves.HEART -> {
            hole(middle, r * 0.75f)
            ring(GAS, 1.55f, 1.4f, 1.dp.toPx(), 20f, 250f)
            ring(GAS, 2.5f, 2.2f, 1.dp.toPx(), 215f, 250f)
            drawCircle(SUN, r * 0.42f, middle + Offset(r * 1.45f, r * 0.48f))
            drawCircle(SUN, r * 0.55f, middle + Offset(-r * 2.05f, -r * 1.26f))
        }
        Leaves.SEVEN -> {
            drawCircle(GAS.copy(alpha = 0.45f), r * 1.3f, middle)
            drawCircle(SUN, r * 0.8f, middle)
            for (k in 0..5) (60f * k + 15).let { away(middle, it, r * 1.95f, r * 1.96f, SUN, r * (if (k % 2 == 0) 0.85f else 0.6f)) }
        }
        Leaves.GATHERED -> {
            drawCircle(GAS, r * 1.15f, middle)
            for (k in 0..4) (72f * k + 40).let {
                away(middle, it, r * 1.55f, r * 2.2f, PLANET.copy(alpha = 0.6f), line)
                away(middle, it, r * 1.55f, r * 1.56f, PLANET, r * (if (k % 2 == 0) 0.8f else 0.55f))
            }
        }
        Leaves.HAIL -> {
            val earth = Offset(size.width * 0.36f, size.height * 0.62f)
            drawCircle(PLANET, r * 1.35f, earth)
            for ((angle, near) in listOf(4f to 2.3f, 32f to 1.7f, 62f to 2.5f, 95f to 1.8f)) {
                away(earth, angle, r * near, r * (near + 0.9f), Ink.amber, line)
                away(earth, angle, r * near, r * near + 1f, GAS, r * 0.55f)
            }
        }
        Leaves.GALAXIES -> galaxyLeaves()
        else -> {}
    }
}

/** The pictures that [sceneLeaves] draws. */
internal val Leaves.scene: Boolean get() = this >= Leaves.SHREDDED

private val SUN = Color(0xFFFFD98A)
private val GAS = Color(0xFFD9782E)
private val PLANET = Color(0xFF5E8296)
