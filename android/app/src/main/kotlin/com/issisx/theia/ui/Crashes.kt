package com.issisx.theia.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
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
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.PRESETS
import com.issisx.theia.model.moonZone
import kotlin.math.PI
import kotlin.math.cbrt
import kotlin.math.cos
import kotlin.math.sin

/** The ready-made crashes and the user's own, each with what comes of it. A tap goes there, and a tap on another one back. */
@Composable
internal fun Crashes(screen: Screen) {
    val params = screen.state.params
    fun take(it: ImpactParams) {
        if (screen.state.aiming) screen.actions.setAiming(false)
        screen.actions.setParams(it.copy(seed = params.seed, particles = params.particles))
    }
    Column(verticalArrangement = Arrangement.spacedBy(5.dp)) {
        Row(verticalAlignment = Alignment.Bottom, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            Title("Pick a crash")
            Txt("and what a test left", Modifier.padding(bottom = 1.dp), size = 11.sp, color = Ink.soft, maxLines = 1, shadow = true)
        }
        ChoiceGrid(PRESETS + null, if (screen.low) columnsForWords(2) else 1, gap = 3.dp) { preset, modifier ->
            if (preset != null) {
                Choice(preset.name, preset.outcome, preset.fits(params), modifier, { take(preset.params) }) { HitPicture(preset.params, screen.low) }
            } else {
                val own = screen.state.own
                Choice("My own", ownText(own), own != null && PRESETS.none { it.fits(params) }, modifier, { own?.let(::take) }) { HitPicture(own ?: params, screen.low) }
            }
        }
    }
}

/** Says where the crash lies, not what will come of it. */
internal fun ownText(own: ImpactParams?): String = when {
    own == null -> "Move a slider"
    own.custom != null -> "Aimed by hand"
    moonZone(own)?.holds(own.angleDeg, own.velocity) == true -> "In the Moon range"
    else -> "Outside the Moon range"
}

@Composable
internal fun Title(text: String, modifier: Modifier = Modifier) =
    Txt(text, modifier, size = 15.sp, weight = FontWeight.SemiBold, maxLines = 1, shadow = true)

/** Something large to pick: its name, what comes of it, and a [picture] in front. */
@Composable
internal fun Choice(name: String, outcome: String, picked: Boolean, modifier: Modifier, onClick: () -> Unit, picture: @Composable () -> Unit) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Row(
        modifier
            .height(38.dp)
            .clip(Corner)
            .background(if (picked) Ink.picked else Ink.field(pressed))
            .semantics(mergeDescendants = true) {
                selected = picked
                contentDescription = "$name: $outcome"
            }
            .press(interaction, onClick = onClick),
        horizontalArrangement = Arrangement.spacedBy(5.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.size(3.dp, 38.dp).background(if (picked) Ink.amber else Color.Transparent))
        picture()
        Column {
            Txt(name, size = 14.sp, weight = FontWeight.SemiBold, maxLines = 1)
            Txt(outcome, size = 11.sp, color = if (picked) Ink.text else Ink.soft, maxLines = 1)
        }
    }
}

/** The two planets at the first touch, to scale, and behind Theia a line as long as her speed. */
@Composable
private fun HitPicture(params: ImpactParams, small: Boolean) = Canvas(Modifier.size(if (small) 26.dp else 34.dp, 30.dp)) {
    val theiaSize = cbrt(params.massRatio) / cbrt(1 - params.massRatio)
    val angle = params.angleDeg * PI.toFloat() / 180
    val r = size.width * 0.23f
    val earth = Offset(r + 1.dp.toPx(), size.height - r - 1.dp.toPx())
    val theia = earth + Offset(cos(angle), -sin(angle)) * (r * (1 + theiaSize))
    val tail = theia + Offset(r * (theiaSize + 0.6f * params.velocity), 0f)
    drawLine(Ink.amber, theia, tail, 1.5.dp.toPx(), StrokeCap.Round)
    drawCircle(Color(0xFF5E8296), r, earth)
    drawCircle(Color(0xFFC97B3C), r * theiaSize, theia)
}
