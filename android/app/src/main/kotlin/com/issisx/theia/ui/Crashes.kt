package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.Kind
import com.issisx.theia.model.Leaves
import com.issisx.theia.model.Preset
import com.issisx.theia.model.kind
import com.issisx.theia.model.lastOf
import com.issisx.theia.model.moonZone
import com.issisx.theia.model.presets
import com.issisx.theia.model.usual
import kotlin.math.PI
import kotlin.math.cbrt
import kotlin.math.cos
import kotlin.math.sin

/**
 * The ready-made crashes of a kind, named after what comes out, and the user's own. A tap goes there, and a tap on another
 * one back. Each kind is found as it was left.
 */
@Composable
internal fun Crashes(screen: Screen) {
    val params = screen.state.params
    val usual = screen.state.usual
    val kind = screen.state.kind
    fun take(it: ImpactParams, to: Kind = kind) {
        if (screen.state.aiming) screen.actions.setAiming(false)
        screen.actions.setUp(it, sandbox = to == Kind.SANDBOX)
    }
    Column(verticalArrangement = Arrangement.spacedBy(5.dp)) {
        Segments(3, Modifier.fillMaxWidth().padding(bottom = 3.dp)) {
            for (it in Kind.entries) Segment(it.title, it == kind, { if (it != kind) take(screen.state.lastOf(it), it) })
        }
        val pick: @Composable (Preset, Modifier) -> Unit = { preset, modifier ->
            val next = preset.like(usual)
            Pick(preset.name, preset.outcome(next.realRock), preset.fits(params), modifier, { take(next) }) { LeftPicture(preset.leaves) }
        }
        val (small, large) = kind.presets.partition { it.params.small }
        val picked = kind.presets.find { it.fits(params) }
        Title(
            when (kind) {
                Kind.PLANETS -> "Pick what comes out"
                Kind.STARS -> "Pick what happens"
                Kind.SANDBOX -> "Pick a start"
            },
        )
        ChoiceGrid(large + null, if (screen.low) columnsForWords(2) else 1, gap = 3.dp) { preset, modifier ->
            if (preset != null) {
                pick(preset, modifier)
            } else {
                val own = screen.state.own[kind]
                val none = if (kind == Kind.SANDBOX) "Move or add a body" else "Move a slider"
                Pick("My own", own?.let(::ownText) ?: none, own != null && picked == null, modifier, { own?.let { take(it.calculatedLike(usual)) } }) {
                    if (params.scene) ScenePicture((own ?: params).bodies) else HitPicture(own ?: params)
                }
            }
        }
        if (small.isNotEmpty()) {
            Txt("Two small, cold worlds", size = 12.sp, color = Ink.soft, maxLines = 1, shadow = true)
            ChoiceGrid(small, columnsForWords(2), gap = 3.dp) { preset, modifier -> pick(preset, modifier) }
        }
        Row(horizontalArrangement = Arrangement.spacedBy(5.dp)) {
            Txt(if (picked != null) "In tests" else "My own", size = 11.sp, color = Ink.amber, maxLines = 1, shadow = true)
            Txt(picked?.outcome(params.realRock) ?: ownText(params), size = 11.sp, color = Ink.text, maxLines = 1, shadow = true)
        }
        if (picked != null) {
            Txt("There after about ${if (picked.hour == 1) "an hour" else "${picked.hour} hours"} on the clock", size = 11.sp, color = Ink.soft, maxLines = 1, shadow = true)
        }
    }
}

/** Says where the crash lies, not what will come of it. */
internal fun ownText(own: ImpactParams): String = when {
    own.scene -> ownSceneText(own.bodies)
    own.custom != null -> "Aimed by hand"
    own.small -> "Two small, cold worlds"
    moonZone(own)?.holds(own.angleDeg, own.velocity) == true -> "In the Moon range"
    else -> "Outside the Moon range"
}

internal val Kind.title: String
    get() = when (this) {
        Kind.PLANETS -> "Planets"
        Kind.STARS -> "Stars, black holes"
        Kind.SANDBOX -> "Sandbox"
    }

@Composable
internal fun Title(text: String, modifier: Modifier = Modifier) =
    Txt(text, modifier, size = 15.sp, weight = FontWeight.SemiBold, maxLines = 1, shadow = true)

/** One of many to pick: its name and a [picture] in front. [detail] is for screen readers, the page shows that of the picked one. */
@Composable
private fun Pick(name: String, detail: String, picked: Boolean, modifier: Modifier, onClick: () -> Unit, picture: @Composable () -> Unit) =
    Field(28.dp, "$name: $detail", picked, modifier, onClick) {
        picture()
        Txt(name, size = 14.sp, weight = FontWeight.SemiBold, maxLines = 1)
    }

/** Something large to pick: its name, what comes of it, and a [picture] in front. */
@Composable
internal fun Choice(name: String, outcome: String, picked: Boolean, modifier: Modifier, onClick: () -> Unit, picture: @Composable () -> Unit) =
    Field(38.dp, "$name: $outcome", picked, modifier, onClick) {
        picture()
        Column {
            Txt(name, size = 14.sp, weight = FontWeight.SemiBold, maxLines = 1)
            Txt(outcome, size = 11.sp, color = if (picked) Ink.text else Ink.soft, maxLines = 1)
        }
    }

/** What can be picked, with an amber edge once it is. */
@Composable
private fun Field(height: Dp, words: String, picked: Boolean, modifier: Modifier, onClick: () -> Unit, content: @Composable RowScope.() -> Unit) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val high = height.forWords
    Row(
        modifier
            .height(high)
            .clip(Corner)
            .background(if (picked) Ink.picked else Ink.field(pressed))
            .semantics(mergeDescendants = true) {
                selected = picked
                contentDescription = words
            }
            .press(interaction, onClick = onClick),
        horizontalArrangement = Arrangement.spacedBy(5.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(3.dp, high).background(if (picked) Ink.amber else Color.Transparent))
        content()
    }
}

/** The two planets at the first touch, to scale, and behind Theia a line as long as her speed. */
@Composable
private fun HitPicture(params: ImpactParams) = Canvas(Modifier.size(30.dp, 26.dp)) {
    val theiaSize = cbrt(params.massRatio) / cbrt(1 - params.massRatio)
    val angle = params.angleDeg * PI.toFloat() / 180
    val r = size.width * 0.23f
    val earth = Offset(r + 1.dp.toPx(), size.height - r - 1.dp.toPx())
    val theia = earth + Offset(cos(angle), -sin(angle)) * (r * (1 + theiaSize))
    val tail = theia + Offset(r * (theiaSize + 0.6f * params.velocity), 0f)
    drawLine(Ink.amber, theia, tail, 1.5.dp.toPx(), StrokeCap.Round)
    drawCircle(if (params.small) COLD else EARTH, r, earth)
    drawCircle(THEIA, r * theiaSize, theia)
}

/** Earth, or the bigger of two small worlds, and what is left around it. Not to scale: it has to be told apart at a glance. */
@Composable
private fun LeftPicture(leaves: Leaves) = Canvas(Modifier.size(30.dp, 26.dp)) {
    if (leaves.scene) return@Canvas sceneLeaves(leaves)
    val earth = Offset(size.width * 0.42f, size.height * 0.5f)
    val r = size.height * 0.22f
    fun moon(angle: Float, far: Float, size: Float, color: Color = Ink.moon) {
        val a = angle * PI.toFloat() / 180
        drawCircle(color, size.dp.toPx(), earth + Offset(cos(a) * far.dp.toPx(), -sin(a) * far.dp.toPx()))
    }
    fun ring(alpha: Float, width: Float) =
        drawOval(Ink.moon.copy(alpha = alpha), earth - Offset(r * 2f, r * 0.85f), Size(r * 4f, r * 1.7f), style = Stroke(width.dp.toPx()))
    val body = if (leaves == Leaves.NOTHING) r * 1.25f else r
    if (leaves == Leaves.RING) ring(0.9f, 2f)
    if (leaves == Leaves.TORN) {
        val way = Size(17.dp.toPx(), 12.dp.toPx())
        drawArc(Ink.amber, -150f, 130f, false, earth + Offset(0f, -way.height / 2), way, style = Stroke(1.5.dp.toPx(), cap = StrokeCap.Round))
    }
    drawCircle(if (leaves == Leaves.STUCK || leaves == Leaves.TORN) COLD else EARTH, body, earth)
    when (leaves) {
        Leaves.MOON -> moon(28f, 12.5f, 3.8f)
        Leaves.MOONS -> for (k in 0..4) moon(72f * k + 25f, 9f + 1.2f * (k * 2 % 3), if (k % 2 == 0) 2.2f else 1.6f)
        // The far half lies behind Earth.
        Leaves.RING -> drawArc(EARTH, 180f, 180f, false, earth - Offset(r, r), Size(2 * r, 2 * r))
        Leaves.THEIA -> {
            val theia = earth + Offset(11.dp.toPx(), -6.dp.toPx())
            drawLine(Ink.amber, theia, theia + Offset(6.dp.toPx(), -4.dp.toPx()), 1.5.dp.toPx(), StrokeCap.Round)
            drawCircle(THEIA, r * 0.6f, theia)
        }
        Leaves.NOTHING -> drawCircle(THEIA, r * 0.55f, earth)
        Leaves.SPRAY -> for (k in 0..5) moon(-40f + 16f * k, 8.5f + 1.8f * (k * 2 % 5), 0.9f, THEIA)
        Leaves.SWARM -> for (k in 0..6) moon(51f * k + 10f, 8.5f + 0.9f * (k * 3 % 4), if (k % 3 == 0) 1.8f else 1.1f)
        // Nothing is left of Earth but the doughnut, flat, and thinner in the middle.
        Leaves.CLOUD -> for ((wide, high, color) in listOf(Triple(2.1f, 1.2f, THEIA), Triple(1.65f, 0.8f, Ink.amber), Triple(0.7f, 0.28f, THEIA)))
            drawOval(color, earth - Offset(r * wide, r * high), Size(2 * r * wide, 2 * r * high))
        Leaves.STUCK -> moon(35f, 7.6f, 3.6f, THEIA)
        Leaves.TORN -> {
            moon(18f, 14f, 3.6f, THEIA)
            for (k in 0..2) moon(14f - 6f * k, 9.6f - 1.4f * k, 0.8f, THEIA)
        }
        else -> {}
    }
}

private val EARTH = Color(0xFF5E8296)
private val COLD = Color(0xFF8E857A)
private val THEIA = Color(0xFFC97B3C)
