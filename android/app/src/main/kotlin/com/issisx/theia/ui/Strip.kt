package com.issisx.theia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Filing
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.RunMode
import com.issisx.theia.model.SimUiState
import kotlinx.coroutines.delay
import kotlin.math.abs

internal val StripHeight = 48.dp

/** How far the narrow strip's timeline is drawn above it; its touch area reaches higher. */
internal val TimelineLine = 22.dp

/** The one thin strip under the picture. In the [narrow] layout its timeline runs along the top, if there is [line]. */
@Composable
internal fun Strip(screen: Screen, narrow: Boolean, line: Boolean, modifier: Modifier = Modifier) {
    val t = screen.state.telemetry
    val memory = screen.memory
    val replay = t.mode == RunMode.REPLAY
    val recorded = t.mode != RunMode.STAGED && t.endHours > 0
    val scrub = remember { Scrub() }
    Column(modifier) {
        if (line) {
            TimelineBar(screen, scrub, Touch - TimelineLine + 6.dp, 6.dp, Modifier.fillMaxWidth().height(Touch).padding(horizontal = 10.dp))
        }
        Row(
            Modifier.fillMaxWidth().height(StripHeight).panel().blockTouches().padding(horizontal = 2.dp),
            horizontalArrangement = Arrangement.spacedBy(if (narrow) 2.dp else 6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            PlayButton(screen, if (narrow) 80.dp else 96.dp)
            if (t.mode == RunMode.STAGED) {
                Approach(screen, narrow, Modifier.weight(1f))
            } else {
                Clock(screen, scrub, if (narrow) Modifier.weight(1f) else Modifier.width(56.dp))
                if (!narrow) {
                    if (recorded) TimelineBar(screen, scrub, 14.dp, 12.dp, Modifier.weight(1f).height(Touch).padding(end = 6.dp))
                    else Spacer(Modifier.weight(1f))
                }
            }
            PaceButton(screen, stacked = narrow)
            // A replay has more buttons than the narrow strip has room for, and its count cannot change.
            if (!(narrow && replay)) CountButton(screen) { memory.toggle(Panel.PARTICLES) }
            if (replay) ReplayExits(screen)
            val open = memory.panel == Panel.MENU
            IconButton(
                if (open) Glyph.CLOSE else Glyph.MENU, if (open) "Close menu" else "Menu", { memory.toggle(Panel.MENU) },
                selected = open, outlined = false,
            )
        }
    }
}

/** START, then pause and resume, then play and stop for a replay. */
@Composable
internal fun PlayButton(screen: Screen, startWidth: Dp) {
    val t = screen.state.telemetry
    val actions = screen.actions
    when (t.mode) {
        RunMode.STAGED -> StartButton(t.settling, t.launchPending, startWidth) {
            screen.memory.panel = Panel.NONE
            actions.start()
        }
        RunMode.RUNNING -> IconButton(Glyph.PAUSE, "Pause", actions::pause, outlined = false, tint = Ink.amber)
        RunMode.PAUSED -> IconButton(Glyph.PLAY, "Resume", actions::resume, outlined = false, tint = Ink.amber)
        RunMode.REPLAY ->
            if (t.playing) {
                IconButton(Glyph.PAUSE, "Stop replay", actions::stopReplay, outlined = false, tint = Ink.amber)
            } else {
                val backward = screen.memory.replayDirection < 0
                IconButton(
                    if (backward) Glyph.BACKWARD else Glyph.PLAY, "Play replay",
                    { screen.memory.run { actions.replay(replayDirection * replaySpeed) } },
                    outlined = false, tint = Ink.amber,
                )
            }
    }
}

/** START stays pressable while the planets settle and then shows how far they are. */
@Composable
private fun StartButton(settling: Float, pending: Boolean, width: Dp, onStart: () -> Unit) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val done = settling.coerceIn(0f, 1f)
    val waiting = pending && done < 1f
    Box(
        Modifier
            .padding(start = 2.dp)
            .width(width)
            .height(Touch - 4.dp)
            .clip(Corner)
            .background(if (waiting) Ink.raised else if (pressed) Color(0xFFD99F2C) else Ink.amber)
            .drawBehind {
                if (waiting) drawRect(Ink.amber, size = Size(size.width * done, 4.dp.toPx()))
            }
            .border(1.dp, Ink.amber, Corner)
            .press(interaction, onClick = onStart),
        contentAlignment = Alignment.Center,
    ) {
        Txt(
            if (waiting) "Ready ${(done * 100).toInt()} %" else "START",
            size = if (waiting) 12.sp else 15.sp, color = if (waiting) Ink.text else Ink.black,
            weight = FontWeight.SemiBold, maxLines = 1,
        )
    }
}

/** Before launch there is no time to show, but there is a course. */
@Composable
internal fun Approach(screen: Screen, short: Boolean, modifier: Modifier) {
    val p = screen.state.preview
    val speed = "${fixed(p.impactSpeedKms, 1)} km/s"
    Txt(
        when {
            !p.hits -> if (short) "Misses" else "Misses by ${fixed(p.missDistance, 1)} R⊕"
            p.impactSpeedKms == 0f -> ""  // the planets are not there yet
            short -> speed
            else -> "${angleText(p.impactAngleDeg)} at $speed"
        },
        modifier.padding(start = 6.dp), size = if (short) 12.sp else 13.sp,
        color = if (p.hits) Ink.soft else Ink.red, maxLines = 1,
    )
}

/** The time on screen, or under the finger, with the event it belongs to or how long the recording is. */
@Composable
private fun Clock(screen: Screen, scrub: Scrub, modifier: Modifier) {
    val state = screen.state
    val t = state.telemetry
    val shown = scrub.hours ?: t.hours
    val replay = t.mode == RunMode.REPLAY
    val event = state.bookmarks.firstOrNull { abs(it.hours - shown) < 1.0 / 120 }
    val note = when {
        scrub.factor < 1f -> "fine ${paceText(scrub.factor)}"
        !replay -> null
        event != null -> event.title
        else -> "/ ${formatHours(t.endHours)}"
    }
    Column(modifier) {
        Txt(
            formatHours(shown), size = 14.sp, weight = FontWeight.Medium,
            color = if (replay || scrub.hours != null) Ink.amber else Ink.text, maxLines = 1,
        )
        if (note != null) Txt(note, size = 11.sp, color = Ink.soft, maxLines = 1)
    }
}

/** A tappable value in the strip. */
@Composable
internal fun StripButton(
    description: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    selected: Boolean = false,
    content: @Composable () -> Unit,
) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Box(
        modifier
            .widthIn(min = Touch)
            .height(Touch)
            .clip(Corner)
            .background(if (pressed || selected) Ink.raised else Color.Transparent)
            .border(1.dp, if (selected) Ink.amber else Color.Transparent, Corner)
            .semantics { contentDescription = description }
            .press(interaction, onClick = onClick)
            .padding(horizontal = 2.dp),
        contentAlignment = Alignment.Center,
    ) { content() }
}

/** The pace asked for, and the one the phone reaches at full speed or, in amber, when it falls short. */
@Composable
private fun PaceButton(screen: Screen, stacked: Boolean) {
    val t = screen.state.telemetry
    val memory = screen.memory
    val replay = t.mode == RunMode.REPLAY
    val asked = if (replay) memory.replayDirection * memory.replaySpeed else t.speed
    val reached = if (t.mode == RunMode.RUNNING) reachedPace(t.rate, t.speed) else null
    val description = "Pace ${paceText(asked)}" + if (reached != null) ", reached ${reachedText(reached)}" else ""
    StripButton(description, { memory.toggle(Panel.PACE) }, selected = memory.panel == Panel.PACE) {
        val wish: @Composable () -> Unit = {
            Txt(
                paceText(asked), size = if (reached != null && stacked) 11.sp else 14.sp,
                color = if (reached != null) Ink.soft else Ink.text, weight = FontWeight.Medium, maxLines = 1,
            )
        }
        val real: @Composable () -> Unit = {
            if (reached != null) Txt(reachedText(reached), size = 14.sp, color = reachedColor(asked), weight = FontWeight.Medium, maxLines = 1)
        }
        if (stacked) {
            Column(horizontalAlignment = Alignment.CenterHorizontally) {
                real()
                wish()
            }
        } else {
            Row(Modifier.padding(horizontal = 4.dp), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                real()
                wish()
            }
        }
    }
}

/** Amber where the phone falls short of what was asked, not where it was told to give all it has. */
internal fun reachedColor(asked: Float) = if (asked >= FULL_PACE) Ink.text else Ink.amber

/** The particle count in use. */
@Composable
internal fun CountButton(screen: Screen, onClick: () -> Unit) {
    val count = particlesInUse(screen)
    StripButton("$count particles", onClick, selected = screen.memory.panel == Panel.PARTICLES) {
        Txt(count, size = 14.sp, weight = FontWeight.Medium, maxLines = 1)
    }
}

private fun particlesInUse(screen: Screen): String =
    particleLabel(screen.state.telemetry.particles.takeIf { it > 0 } ?: screen.state.params.particles)

/** The two ways out of a replay. A branch replaces what was recorded after this moment, so it may ask for a second tap. */
@Composable
internal fun RowScope.ReplayExits(screen: Screen) {
    var armed by rememberArmed()
    StripButton(
        if (armed) "Tap again" else "Branch from here",
        {
            if (armed || !unsaved(screen)) screen.actions.branchHere() else armed = true
        },
    ) {
        if (armed) Txt("Tap\nagain", size = 12.sp, color = Ink.red, weight = FontWeight.Medium, align = TextAlign.Center)
        else Txt("Branch", size = 13.sp, color = Ink.amber, weight = FontWeight.Medium, maxLines = 1)
    }
    StripButton("Back to live", screen.actions::goLive) {
        Txt("Live", size = 13.sp, weight = FontWeight.Medium, maxLines = 1)
    }
}

/** How fast time runs: a slider for the simulation, direction and speeds for a replay. */
@Composable
internal fun PaceControl(screen: Screen, modifier: Modifier = Modifier) {
    if (screen.state.telemetry.mode == RunMode.REPLAY) ReplaySpeeds(screen, modifier) else LivePace(screen, modifier)
}

@Composable
private fun LivePace(screen: Screen, modifier: Modifier) {
    val t = screen.state.telemetry
    // The finger's setting is shown until the engine reports it back.
    var dragged by remember { mutableStateOf<Float?>(null) }
    val speed = dragged ?: t.speed
    LaunchedEffect(dragged) {
        if (dragged != null) {
            delay(800)
            dragged = null
        }
    }
    // The end of the scale follows what the phone can do, but holds still under the finger.
    var stops by remember { mutableStateOf(paceStops(t.reach)) }
    if (dragged == null) stops = paceStops(t.reach)
    ValueBar(
        label = "Pace", value = paceText(speed), description = "Pace of the simulation",
        fraction = paceFraction(speed, stops), modifier = modifier.fillMaxWidth(), height = Touch,
        onChange = {
            val next = paceFromFraction(it, stops)
            if (next != speed) {
                dragged = next
                screen.actions.setSpeed(next)
            }
        },
    )
}

@Composable
private fun ReplaySpeeds(screen: Screen, modifier: Modifier) {
    val t = screen.state.telemetry
    val memory = screen.memory
    val direction = if (!t.playing) 0 else if (t.speed < 0f) -1 else 1
    fun play(dir: Int) {
        memory.replayDirection = dir
        screen.actions.replay(dir * memory.replaySpeed)
    }
    FitGrid(8, modifier.fillMaxWidth()) {
        IconButton(Glyph.BACKWARD, "Play backward", { play(-1) }, selected = direction < 0, outlined = false, height = Cell, fill = true)
        IconButton(Glyph.PLAY, "Play forward", { play(1) }, selected = direction > 0, outlined = false, height = Cell, fill = true)
        for (speed in REPLAY_SPEEDS) {
            Chip(
                paceText(speed), memory.replaySpeed == speed,
                {
                    memory.replaySpeed = speed
                    if (direction != 0) screen.actions.replay(direction * speed)
                },
                Modifier.widthIn(min = Touch), mono = true, size = 12.sp,
            )
        }
    }
}

/**
 * How many particles to simulate. Before launch the choice applies as the finger lifts; a run keeps
 * its count, so there the choice comes with a restart.
 */
@Composable
internal fun ParticleControl(screen: Screen, modifier: Modifier = Modifier) {
    val params = screen.state.params
    val staged = screen.state.telemetry.mode == RunMode.STAGED
    var choice by remember(params.particles, staged) { mutableStateOf(params.particles) }
    Column(modifier) {
        ValueBar(
            label = "Particles", description = "Number of particles",
            value = if (choice == 0 && params.particles == 0) "Auto ${particlesInUse(screen)}".removeSuffix(" Auto") else particleLabel(choice),
            modifier = Modifier.fillMaxWidth(), height = Touch, fraction = particleFraction(choice), stops = ImpactParams.PARTICLE_CHOICES.size,
            onChange = { choice = particlesFromFraction(it) },
            onRelease = { if (staged && choice != params.particles) screen.actions.setParams(params.copy(particles = choice)) },
        )
        if (!staged && choice != params.particles) {
            ReplaceButton(
                "Restart with ${particleLabel(choice)}", screen,
                {
                    screen.memory.panel = Panel.NONE
                    screen.actions.reset()
                    screen.actions.setParams(params.copy(particles = choice))
                    screen.actions.start()
                },
                Modifier.fillMaxWidth().padding(top = 4.dp), ButtonKind.PRIMARY,
            )
        }
    }
}

/** While the slingshot is on: what to do on the picture, how, and the way out. */
@Composable
internal fun AimBar(screen: Screen, modifier: Modifier = Modifier) {
    val state = screen.state
    Column(modifier.fillMaxWidth().panel().blockTouches().padding(6.dp), verticalArrangement = Arrangement.spacedBy(4.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Txt(aimInstruction(state.aimTool), Modifier.weight(1f).padding(horizontal = 6.dp))
            Button("Done", { screen.actions.setAiming(false) }, Modifier.width(72.dp))
        }
        AimChoices(state.aimTool, state.aimPlane, screen.actions)
    }
}

/** One line on the picture while heat holds the physics back. */
@Composable
internal fun WarmLine(duty: Double, modifier: Modifier = Modifier) {
    if (duty >= 0.95) return
    Txt("Android reports severe heat: physics at ${formatPercent(duty * 100)}", modifier, size = 12.sp, color = Ink.amber, align = TextAlign.Start, shadow = true)
}

/** One line on the picture about a run on its way to or from storage, or why that failed. */
@Composable
internal fun FileLine(state: SimUiState) {
    val filing = state.filing
    val problem = state.fileProblem
    val text = when (filing) {
        is Filing.Saving -> savingText(filing.progress)
        is Filing.Loading -> "Opening"
        null -> problem ?: if (state.lab.running != null) "Night lab: ${labText(state.lab)}" else return
    }
    Txt(text, size = 12.sp, color = if (problem != null && filing == null) Ink.red else Ink.text, align = TextAlign.Start, shadow = true)
}
