package com.issisx.theia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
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
import androidx.compose.foundation.shape.RoundedCornerShape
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
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.Filing
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.Kind
import com.issisx.theia.model.RunMode
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.kind
import kotlin.math.abs
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.TimeSource
import kotlinx.coroutines.delay

private val PlayShape = RoundedCornerShape(14.dp)

/** The one button that matters most, in every layout and on every page in the same place. */
private val PlayHeight = 60.dp

/** START, then pause and resume with the way back to a start, then play and stop for a replay with the two ways out of it. */
@Composable
internal fun PlayRow(screen: Screen, modifier: Modifier = Modifier) {
    val t = screen.state.telemetry
    val actions = screen.actions
    if (t.mode == RunMode.STAGED) return Box(modifier) { StartButton(t.settling, t.launchPending, actions::start) }
    Row(modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
        PlayButton(screen)
        if (t.mode == RunMode.REPLAY) {
            // Going back to the run is what most want; a branch replaces what was recorded after this moment.
            Column(Modifier.weight(1f)) {
                Button("Back to live", actions::goLive, Modifier.fillMaxWidth(), height = 32.dp, size = 14.sp)
                ReplaceButton("Branch from here", screen, actions::branchHere, Modifier.fillMaxWidth(), ButtonKind.QUIET, height = 28.dp)
            }
        } else {
            ReplaceButton("New crash", screen, actions::reset, Modifier.weight(1f), height = Touch, size = 14.sp)
        }
    }
}

/** Pause, resume, or play and stop for a replay. */
@Composable
internal fun PlayButton(screen: Screen) {
    val t = screen.state.telemetry
    val actions = screen.actions
    when {
        t.mode == RunMode.RUNNING -> PlayIcon(Glyph.PAUSE, "Pause", actions::pause)
        t.mode == RunMode.PAUSED -> PlayIcon(Glyph.PLAY, "Resume", actions::resume)
        t.playing -> PlayIcon(Glyph.PAUSE, "Stop replay", actions::stopReplay)
        else -> PlayIcon(if (screen.memory.replayDirection < 0) Glyph.BACKWARD else Glyph.PLAY, "Play replay") {
            screen.memory.run { actions.replay(replayDirection * replaySpeed) }
        }
    }
}

@Composable
private fun PlayIcon(icon: Glyph, description: String, onClick: () -> Unit) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    Box(
        Modifier
            .size(PlayHeight)
            .clip(CircleShape)
            .background(if (pressed) Ink.amberPressed else Ink.amber)
            .semantics { contentDescription = description }
            .press(interaction, onClick = onClick),
        contentAlignment = Alignment.Center,
    ) { Icon(icon, Ink.black, 24.dp) }
}

/** START stays pressable while the planets settle and then shows how far they are. */
@Composable
private fun StartButton(settling: Float, pending: Boolean, onStart: () -> Unit) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val done = settling.coerceIn(0f, 1f)
    val waiting = pending && done < 1f
    // It appears under the finger that has just asked for a new crash, twice if a run was at stake: that is no start.
    val appeared = remember { TimeSource.Monotonic.markNow() }
    Box(
        Modifier
            .fillMaxWidth()
            .height(PlayHeight)
            .clip(PlayShape)
            .background(if (waiting) Ink.raised else if (pressed) Ink.amberPressed else Ink.amber)
            .drawBehind {
                if (waiting) drawRect(Ink.amber, size = Size(size.width * done, 6.dp.toPx()))
            }
            .border(1.dp, Ink.amber, PlayShape)
            .press(interaction) { if (appeared.elapsedNow() > 700.milliseconds) onStart() },
        contentAlignment = Alignment.Center,
    ) {
        Txt(
            if (waiting) "Ready ${(done * 100).toInt()} %" else "START",
            size = if (waiting) 16.sp else 24.sp, color = if (waiting) Ink.text else Ink.black,
            weight = FontWeight.SemiBold, maxLines = 1,
        )
    }
}

/** The crash at hand: how Theia hits before the start, and how far it has come after that. */
@Composable
internal fun HomePage(screen: Screen) {
    HomeTop(screen)
    HomeLines(screen)
}

/** What matters most of it. */
@Composable
internal fun HomeTop(screen: Screen) {
    if (screen.state.telemetry.mode == RunMode.STAGED) Crashes(screen) else Progress(screen)
}

/** All the rest of it, small. */
@Composable
internal fun HomeLines(screen: Screen) {
    val state = screen.state
    if (state.telemetry.mode != RunMode.STAGED) {
        Facts(screen, results(state))
        Lines(
            screen,
            listOf(
                Opening(Item.AWAY, "Auto-pause", pauseText(state.pauseEvery, state.params)) { AwayPause(screen) },
                particleLine(screen), Opening(Item.SETUP, "Crash", crashText(screen)) { RunSetup(screen) },
            ),
        )
    } else if (state.aiming) {
        AimPage(screen)
    } else {
        val params = state.params
        when (state.kind) {
            Kind.PLANETS -> Hit(screen)
            Kind.STARS, Kind.GALAXIES -> Meet(screen)
            Kind.SANDBOX -> Bodies(screen)
        }
        if (!params.small && !params.scene) Rock(screen)
        Lines(screen, setupLines(screen) + particleLine(screen) + Opening(Item.PACE, "Sim speed", paceText(state.telemetry.speed)) { LivePace(screen, Modifier) })
        val forecast = if (params.scene) forecastText(state.preview, params) else if (meets(state.preview)) meetingText(state.preview, params.small) else null
        if (forecast != null) Txt(forecast, size = 11.sp, color = Ink.soft, shadow = true)
    }
}

/** A run: its clock, its time line, and how fast it goes. */
@Composable
private fun Progress(screen: Screen) {
    val scrub = remember { Scrub() }
    val recorded = screen.state.telemetry.endHours > 0
    if (screen.low) {
        Clock(screen, scrub) { modifier ->
            if (recorded) TimelineBar(screen, scrub, 14.dp, 12.dp, modifier.height(52.dp).padding(horizontal = 10.dp))
        }
        // There is no room for names along this one.
        FitGrid(3, Modifier.fillMaxWidth()) {
            for (mark in screen.state.bookmarks) {
                Button("${mark.titleIn(screen.state.params)} ${clockText(mark.hours, screen.state.params)}", { screen.actions.scrubTo(mark.hours) }, kind = ButtonKind.QUIET, height = 28.dp)
            }
        }
    } else {
        Clock(screen, scrub, null)
        if (recorded) UprightTimeline(screen, scrub, Modifier.fillMaxWidth().height(160.dp))
    }
    Pace(screen)
}

/** The time on screen, or under the finger, with the event it belongs to or how long the recording is. */
@Composable
private fun Clock(screen: Screen, scrub: Scrub, control: (@Composable (Modifier) -> Unit)?) {
    val state = screen.state
    val t = state.telemetry
    val shown = scrub.hours ?: t.hours
    val replay = t.mode == RunMode.REPLAY
    val event = state.bookmarks.firstOrNull { abs(it.hours - shown) < 1.0 / 120 }
    Big(
        screen, clockUnit(state.params).let { if (replay) "Replay, $it" else it.replaceFirstChar(Char::uppercase) }, clockText(shown, state.params), First,
        color = if (replay || scrub.hours != null) Ink.amber else Ink.text,
        note = when {
            scrub.factor < 1f -> "fine ${paceText(scrub.factor)}"
            // Without that word a run from yesterday looks like a new setup gone wrong.
            !replay -> if (t.mode != RunMode.PAUSED) runningText(shown, t.rate, state.params) else if (state.reopened) "your last run" else "paused"
            event != null -> event.titleIn(state.params)
            else -> "of ${clockText(t.endHours, state.params)}"
        },
        control = control,
    )
}

/** All that is left of a run's numbers when the controls are folded. */
@Composable
internal fun FoldedClock(screen: Screen) = Clock(screen, remember { Scrub() }, null)

/** How fast time runs: a slider for the simulation, direction and speeds for a replay. */
@Composable
private fun Pace(screen: Screen) {
    val t = screen.state.telemetry
    val memory = screen.memory
    if (t.mode == RunMode.REPLAY) {
        Big(screen, "Replay speed", paceText(memory.replayDirection * memory.replaySpeed), Third, least = 96.dp.forWords) { ReplaySpeeds(screen, it) }
        return
    }
    val reached = if (t.mode == RunMode.RUNNING) reachedPace(t.rate, t.speed) else null
    Big(
        screen, "Simulation speed", if (reached == null) paceText(t.speed) else reachedText(reached), Third,
        color = if (reached == null) Ink.text else reachedColor(t.speed),
        note = if (reached == null) null else "of ${paceText(t.speed)}",
    ) { LivePace(screen, it) }
}

/** Amber where the phone falls short of what was asked, not where it was told to give all it has. */
internal fun reachedColor(asked: Float) = if (asked >= FULL_PACE) Ink.text else Ink.amber

private fun particlesInUse(screen: Screen): String =
    particleLabel(screen.state.telemetry.particles.takeIf { it > 0 } ?: screen.state.params.particles)

private fun particleLine(screen: Screen) = Opening(
    // Two of these lines side by side leave no room for another word; the open line has it too.
    Item.PARTICLES, "Particles", particlesInUse(screen) + if (screen.state.params.particles == 0 && !screen.low) " auto" else "",
) { ParticleControl(screen) }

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
        label = "Simulation speed", value = paceText(speed), description = "Pace of the simulation",
        fraction = paceFraction(speed, stops), modifier = modifier.fillMaxWidth(), bare = true, knob = 6.dp,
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
    Column(modifier) {
        Segments(4, Modifier.fillMaxWidth()) {
            for (speed in REPLAY_SPEEDS) {
                Segment(
                    paceText(speed), memory.replaySpeed == speed,
                    {
                        memory.replaySpeed = speed
                        if (direction != 0) screen.actions.replay(direction * speed)
                    },
                    mono = true,
                )
            }
        }
        Segments(2, Modifier.fillMaxWidth().padding(top = 2.dp)) {
            Segment("Backward", direction < 0, { play(-1) })
            Segment("Forward", direction > 0, { play(1) })
        }
    }
}

/** Where a run pauses while the app is out of sight. */
@Composable
private fun AwayPause(screen: Screen) {
    Column {
        Segments(3, Modifier.fillMaxWidth()) {
            for (hours in SimUiState.PAUSE_CHOICES) {
                Segment(pauseText(hours, screen.state.params), screen.state.pauseEvery == hours, { screen.actions.setPauseEvery(hours) })
            }
        }
        Txt(
            if (screen.state.pauseEvery > 0) "Out of the app, a run pauses every ${pauseText(screen.state.pauseEvery, screen.state.params)} and your phone tells you. Tap Continue in that message to go on."
            else "Out of the app, a run goes on until you stop it.",
            Modifier.padding(top = 4.dp), size = 11.sp, color = Ink.soft, align = TextAlign.Start, shadow = true,
        )
    }
}

/**
 * How many particles to simulate. Before launch the choice applies as the finger lifts; a run keeps
 * its count, so there the choice comes with a new crash.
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
            modifier = Modifier.fillMaxWidth(), bare = true, fraction = particleFraction(choice), stops = ImpactParams.PARTICLE_CHOICES.size,
            onChange = { choice = particlesFromFraction(it) },
            onRelease = { if (staged && choice != params.particles) screen.actions.setParams(params.copy(particles = choice)) },
        )
        // More than chosen, and no other choice that is still on its way: the scene needs them, see fewestFor() in the engine.
        val used = screen.state.telemetry.particles
        if (staged && params.scene && params.particles in 1 until used && used !in ImpactParams.PARTICLE_CHOICES) {
            Txt(
                "This scene takes ${particleLabel(used)}, so that ${if (params.galaxies) "each galaxy" else "its lightest body"} gets enough of them.",
                Modifier.padding(top = 4.dp), size = 11.sp, color = Ink.soft, align = TextAlign.Start, shadow = true,
            )
        }
        if (!staged && choice != params.particles) {
            ReplaceButton(
                "New crash with ${particleLabel(choice)}", screen,
                {
                    screen.memory.openHome()
                    screen.actions.reset()
                    screen.actions.setParams(params.copy(particles = choice))
                },
                Modifier.fillMaxWidth().padding(top = 4.dp), ButtonKind.PRIMARY,
            )
        }
    }
}

/** One line on the picture while heat holds the app back. */
@Composable
internal fun WarmLine(duty: Double, modifier: Modifier = Modifier) {
    if (duty >= 0.95) return
    Txt("Phone hot, cooling down: the app runs at ${formatPercent(duty * 100)}", modifier, size = 12.sp, color = Ink.amber, align = TextAlign.Start, shadow = true)
}

/** One line on the picture about a run on its way to or from storage, or why that failed. */
@Composable
internal fun FileLine(state: SimUiState) {
    val filing = state.filing
    val problem = state.fileProblem
    val text = when (filing) {
        is Filing.Saving -> savingText(filing.progress)
        is Filing.Loading -> "Opening"
        null -> problem ?: if (state.lab.running != null) "Night lab: ${labText(state.lab, state.preview.escapeKms)}" else return
    }
    Txt(text, size = 12.sp, color = if (problem != null && filing == null) Ink.red else Ink.text, align = TextAlign.Start, shadow = true)
}
