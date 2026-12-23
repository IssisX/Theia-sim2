package com.issisx.theia.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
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
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.issisx.theia.model.RunMode
import kotlinx.coroutines.delay

/** The controls that move time, for whichever mode the simulation is in. */
@Composable
internal fun Transport(screen: Screen, modifier: Modifier = Modifier) {
    val t = screen.state.telemetry
    BoxWithConstraints(modifier.fillMaxWidth()) {
        val wide = maxWidth >= 600.dp
        when (t.mode) {
            RunMode.STAGED -> StartButton(t.settling, t.launchPending, screen.actions::start)
            RunMode.RUNNING -> Running(screen, wide)
            RunMode.PAUSED -> Paused(screen)
            RunMode.REPLAY -> Replay(screen, wide)
        }
    }
}

/** START stays pressable while the planets settle and then shows that it is waiting for them. */
@Composable
private fun StartButton(settling: Float, pending: Boolean, onStart: () -> Unit) {
    val interaction = remember { MutableInteractionSource() }
    val pressed by interaction.collectIsPressedAsState()
    val settled = settling >= 1f
    val percent = (settling.coerceIn(0f, 1f) * 100).toInt()
    val waiting = pending && !settled
    val fill = if (pressed) Color(0xFFD99F2C) else Ink.amber
    Column(
        Modifier
            .fillMaxWidth()
            .height(56.dp)
            .clip(Corner)
            .background(if (waiting) Ink.raised else fill)
            .drawBehind {
                if (waiting) drawRect(Ink.amber, size = Size(size.width * settling.coerceIn(0f, 1f), 4.dp.toPx()))
            }
            .border(1.dp, Ink.amber, Corner)
            .press(interaction, onClick = onStart),
        verticalArrangement = Arrangement.Center,
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        val content = if (waiting) Ink.text else Ink.black
        Txt(
            if (waiting) "Starts when settled $percent %" else "START",
            size = if (waiting) 15.sp else 18.sp, color = content, weight = FontWeight.SemiBold,
        )
        if (!settled && !waiting) Txt("Planets settling $percent %", size = 11.sp, color = content)
    }
}

/** A button that only acts on a second press, for things that cannot be undone. */
@Composable
internal fun ConfirmButton(label: String, onConfirm: () -> Unit, modifier: Modifier = Modifier) {
    var armed by remember { mutableStateOf(false) }
    LaunchedEffect(armed) {
        if (armed) {
            delay(3000)
            armed = false
        }
    }
    Button(
        if (armed) "Tap again" else label,
        {
            if (armed) onConfirm()
            armed = !armed
        },
        modifier,
        kind = if (armed) ButtonKind.DANGER else ButtonKind.NORMAL,
    )
}

@Composable
private fun Running(screen: Screen, wide: Boolean) {
    val pause: @Composable (Modifier) -> Unit = {
        Button("Pause", screen.actions::pause, it, ButtonKind.PRIMARY, icon = Glyph.PAUSE)
    }
    val setup: @Composable (Modifier) -> Unit = { ConfirmButton("New setup", screen.actions::reset, it) }
    if (wide) {
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
            pause(Modifier.width(128.dp))
            Pace(screen, Modifier.weight(1f))
            setup(Modifier.width(112.dp))
        }
    } else {
        Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                pause(Modifier.weight(1.6f))
                setup(Modifier.weight(1f))
            }
            Pace(screen, Modifier.fillMaxWidth())
        }
    }
}

/** How fast live physics should go, next to how fast it actually goes. */
@Composable
private fun Pace(screen: Screen, modifier: Modifier) {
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
    Row(modifier, verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.width(60.dp)) {
            Txt("Pace", size = 11.sp, color = Ink.soft)
            Txt(paceText(speed), size = 14.sp, weight = FontWeight.Medium, maxLines = 1)
        }
        Slider(
            fraction = paceFraction(speed),
            description = "Pace of the simulation",
            valueText = paceText(speed),
            onChange = {
                val next = paceFromFraction(it)
                if (next != speed) {
                    dragged = next
                    screen.actions.setSpeed(next)
                }
            },
            modifier = Modifier.weight(1f),
        )
        Column(Modifier.width(84.dp), horizontalAlignment = Alignment.End) {
            Txt("Achieved", size = 11.sp, color = Ink.soft, maxLines = 1)
            Txt("${fixed(t.rate, 2)} h/s", size = 14.sp, maxLines = 1, align = TextAlign.End)
        }
    }
}

@Composable
private fun Paused(screen: Screen) {
    var saved by remember { mutableStateOf(false) }
    LaunchedEffect(saved) {
        if (saved) {
            delay(2000)
            saved = false
        }
    }
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
        Button("Resume", screen.actions::resume, Modifier.weight(1.4f), ButtonKind.PRIMARY, icon = Glyph.PLAY)
        Button(
            if (saved) "Saved" else "Save run",
            {
                val names = screen.state.experiments.map { it.name }
                screen.actions.saveExperiment(defaultRunName(screen.state.params, names))
                saved = true
            },
            Modifier.weight(1f),
            enabled = !saved,
        )
        ConfirmButton("New setup", screen.actions::reset, Modifier.weight(1f))
    }
}

@Composable
private fun Replay(screen: Screen, wide: Boolean) {
    val t = screen.state.telemetry
    val memory = screen.memory
    val direction = if (!t.playing) 0 else if (t.speed < 0f) -1 else memory.replayDirection
    fun play(dir: Int) {
        memory.replayDirection = dir
        screen.actions.replay(dir * memory.replaySpeed)
    }
    val buttons: @Composable (Dp) -> Unit = { width ->
        IconButton(Glyph.BACKWARD, "Play backward", { play(-1) }, selected = direction < 0, width = width)
        IconButton(Glyph.STOP, "Stop replay", screen.actions::stopReplay, selected = direction == 0, width = width)
        IconButton(Glyph.PLAY, "Play forward", { play(1) }, selected = direction > 0, width = width)
    }
    val speeds: @Composable (Modifier) -> Unit = { modifier ->
        Row(modifier, horizontalArrangement = Arrangement.spacedBy(3.dp)) {
            for (speed in REPLAY_SPEEDS) {
                Chip(
                    paceText(speed), memory.replaySpeed == speed,
                    {
                        memory.replaySpeed = speed
                        if (direction != 0) screen.actions.replay(direction * speed)
                    },
                    Modifier.weight(1f), mono = true, size = 12.sp,
                )
            }
        }
    }
    val branch: @Composable (Modifier) -> Unit = {
        Button("Branch from here", screen.actions::branchHere, it, ButtonKind.PRIMARY)
    }
    val live: @Composable (Modifier) -> Unit = { Button("Back to live", screen.actions::goLive, it) }

    if (wide) {
        Row(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalAlignment = Alignment.CenterVertically) {
            buttons(48.dp)
            speeds(Modifier.weight(1f).padding(horizontal = 4.dp))
            branch(Modifier.width(150.dp))
            live(Modifier.width(112.dp))
        }
    } else {
        BoxWithConstraints {
            if (maxWidth >= 390.dp) {
                Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        buttons(44.dp)
                        branch(Modifier.weight(1.35f))
                        live(Modifier.weight(1f))
                    }
                    speeds(Modifier.fillMaxWidth())
                }
            } else {
                Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
                    Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                        Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) { buttons(48.dp) }
                    }
                    speeds(Modifier.fillMaxWidth())
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        branch(Modifier.weight(1.4f))
                        live(Modifier.weight(1f))
                    }
                }
            }
        }
    }
}
