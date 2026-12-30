package com.issisx.theia.engine

import android.app.Application
import android.content.ClipData
import android.content.ClipboardManager
import android.graphics.Bitmap
import android.net.Uri
import android.os.SystemClock
import android.view.Surface
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameMillis
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.issisx.theia.data.AppSettings
import com.issisx.theia.data.ExperimentRepository
import com.issisx.theia.data.LabRepository
import com.issisx.theia.data.SettingsStore
import com.issisx.theia.engine.NativeEngine.Command
import com.issisx.theia.engine.NativeEngine.RunFile
import com.issisx.theia.model.AimPlane
import com.issisx.theia.model.AimTool
import com.issisx.theia.model.BodyType
import com.issisx.theia.model.CameraSnap
import com.issisx.theia.model.Covered
import com.issisx.theia.model.Experiment
import com.issisx.theia.model.Filing
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.Kind
import com.issisx.theia.model.LabCell
import com.issisx.theia.model.LabCrash
import com.issisx.theia.model.NightLab
import com.issisx.theia.model.Overlay
import com.issisx.theia.model.RunMode
import com.issisx.theia.model.SimActions
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.Telemetry
import com.issisx.theia.model.ViewMode
import com.issisx.theia.model.Way
import com.issisx.theia.model.holdsBack
import com.issisx.theia.model.kind
import com.issisx.theia.model.labWorld
import com.issisx.theia.model.withCrash
import java.io.File
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineExceptionHandler
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.MainScope
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/** Held by whoever works on the files of saved runs, also while a closed simulator is still writing and the next one starts. */
private val files = Mutex()

/**
 * How many runs are just being written, saved ones and those that are only kept, also for simulators that are closed
 * already. Android must not end the app before that is done.
 */
internal val saves: StateFlow<Int> get() = savesNow
private val savesNow = MutableStateFlow(0)

/** Full or broken storage may cost a setting or a name, but never the run that is going on. */
private val quietly = CoroutineExceptionHandler { _, failure -> NativeEngine.note("Storage: $failure") }

/** Stands for the run that [ExperimentRepository.keep] has put aside; saved runs have ids from 1 on. */
private const val KEPT = 0L

/** What is put aside of the unsaved run on screen: all of it, or what it was at an earlier moment. */
private enum class Copy { NONE, EARLIER, ALL }

/** How large the copy of a run that goes on may become: with 250,000 particles about 40 moments, evenly spread. */
private const val EARLIER_BYTES = 256L shl 20

/** A pace that no phone reaches: as fast as it goes. */
private const val FULL_SPEED = 1000.0

/**
 * Owns the native engine. Lives as long as the app's process and not only as long as its window, so that a run
 * outlives folding, rotation and trips to other apps, even when Android takes the window apart meanwhile.
 * Main thread only.
 */
class SimViewModel(app: Application) : AndroidViewModel(app), SimActions {
    private class Window(val surface: Surface, val width: Int, val height: Int, val pxPerDp: Float, val screen: suspend () -> Bitmap?)

    private val store = SettingsStore(app)
    private val runs = ExperimentRepository(app)
    private val labRuns = LabRepository(app)
    private val haptics = Haptics(app)
    private val sound = Sound()
    private val album = Album(app)

    /** The user wants to pick the place of the album. The window that is there asks for it and answers with [placeAlbum]. */
    internal val placeWanted = Channel<Unit>(Channel.CONFLATED)

    private var engine = 0L
    private val ready = CompletableDeferred<Unit>()
    private var window: Window? = null
    private var covered = Covered()

    private val values = DoubleArray(4096)  // as many as the bridge ever writes
    private val clock = DoubleArray(Hits.CLOCK)
    private val hits = Hits()
    private var reads = 0

    /** The number of the last settings that the engine was given. Until it has them, what it says about them is older. */
    private var given = 0L

    /** While true the engine is read on every frame. */
    private val moving = MutableStateFlow(false)
    private var watchUntil = 0L

    private val ui = MutableStateFlow(SimUiState())
    val state: StateFlow<SimUiState> = ui.asStateFlow()

    /** Shown time over recorded time. Compose state of its own, because it changes on every frame. */
    var playhead by mutableFloatStateOf(0f)
        private set

    init {
        viewModelScope.launch {
            val saved = store.settings.first()
            ui.update {
                it.copy(own = saved.own, sandbox = saved.sandbox, ownRock = saved.ownRock).withCrash(saved.lastParams).copy(
                    viewMode = saved.viewMode, overlays = saved.overlays,
                    softness = saved.softness, gasSoftness = saved.gasSoftness, realPlanets = saved.realPlanets, sunlight = saved.sunlight, liquidSkin = saved.liquidSkin, cutOpen = saved.cutOpen,
                    shockInside = saved.shockInside, debrisRain = saved.debrisRain, vaporCloud = saved.vaporCloud, magmaOcean = saved.magmaOcean,
                    fullSharpness = saved.fullSharpness,
                    sound = saved.sound, haptics = saved.haptics,
                    pauseEvery = saved.pauseEvery,
                )
            }
            engine = NativeEngine.create(saved.autoParticles, app.cacheDir.path, app.codeCacheDir.path)
            send(Command.VIEW_MODE, saved.viewMode.ordinal.toDouble())
            send(Command.OVERLAYS, maskOf(saved.overlays))
            send(Command.SOFTNESS, saved.softness.toDouble())
            send(Command.GAS_SOFTNESS, saved.gasSoftness.toDouble())
            send(Command.REAL_PLANETS, if (saved.realPlanets) 1.0 else 0.0)
            send(Command.SUNLIGHT, if (saved.sunlight) 1.0 else 0.0)
            send(Command.LIQUID_SKIN, if (saved.liquidSkin) 1.0 else 0.0)
            send(Command.CUT_OPEN, if (saved.cutOpen) 1.0 else 0.0)
            send(Command.SHOCK_INSIDE, if (saved.shockInside) 1.0 else 0.0)
            send(Command.DEBRIS_RAIN, if (saved.debrisRain) 1.0 else 0.0)
            send(Command.VAPOR_CLOUD, if (saved.vaporCloud) 1.0 else 0.0)
            send(Command.MAGMA_OCEAN, if (saved.magmaOcean) 1.0 else 0.0)
            send(Command.FULL_SHARPNESS, if (saved.fullSharpness) 1.0 else 0.0)
            push(saved.lastParams)
            pushCovered()
            window?.run { NativeEngine.setSurface(engine, surface, width, height, pxPerDp) }
            ready.complete(Unit)
        }
        viewModelScope.launch(quietly) {
            runs.experiments.collect { list -> ui.update { it.copy(experiments = list) } }
        }
        viewModelScope.launch(quietly) {
            labRuns.crashes.collect { list -> ui.update { it.copy(lab = it.lab.copy(crashes = list)) } }
        }
        viewModelScope.launch { album.state.collect { state -> ui.update { it.copy(album = state) } } }
        viewModelScope.launch {
            ready.await()
            ui.map { it.kind == Kind.SANDBOX }.distinctUntilChanged().collect { send(Command.SANDBOX, if (it) 1.0 else 0.0) }
        }
    }

    /**
     * Call once after the start, with what [left] was when Android has ended the app out of sight since then, or else
     * with null. Brings back the saved run that was on screen then, or a run that was not saved, however the app ended.
     */
    internal fun begin(left: Long?) {
        viewModelScope.launch(quietly) {
            ready.await()
            val run = left ?: KEPT
            // When the app was closed only a moment ago, the run may still be on its way into its file.
            val coming = saves.value > 0
            if (coming) ui.update { it.copy(filing = Filing.Loading(run)) }
            val file = files.withLock { io { if (run == KEPT) runs.takeKept() else runs.file(run).takeIf { it.exists() } } }
            if (coming) ui.update { it.copy(filing = null) }
            // Whatever has been tapped meanwhile, it is worth less than this run.
            if (file != null) open(file, run, byItself = true)
            files.withLock { io { runs.tidy(but = file) } }
        }
    }

    /** Which run is on screen: the id of a saved one, or [KEPT] for one that is only put aside. */
    internal val left: Long get() = ui.value.currentExperimentId ?: KEPT

    override fun onCleared() {
        MainScope().launch(start = CoroutineStart.UNDISPATCHED) { album.write(ui.value) }
        val closing = engine
        engine = 0
        awayNow.value = false
        haptics.rest()
        sound.rest()
        if (closing == 0L) return
        NativeEngine.command(closing, Command.PAUSE.ordinal, 0.0)
        // Swiped away, the app may still have its window for a while.
        if (window != null) NativeEngine.setSurface(closing, null, 0, 0, 1f)
        val copies = if (unsaved && copy != Copy.ALL) 1 else 0
        savesNow.update { it + copies }
        // Waits for the GPU and for a run that is just being written, which must not hold up the screen. In line for
        // the files from now on, so that a simulator that is opened next finds them as they will stay.
        MainScope().launch(start = CoroutineStart.UNDISPATCHED) {
            files.withLock {
                if (unsaved && copy != Copy.ALL) putAside(closing)
                io {
                    if (unsaved) runs.putKeptBack() else runs.dropKept()
                    NativeEngine.destroy(closing)
                }
            }
            savesNow.update { it - copies }
        }
    }

    // --- The picture ----------------------------------------------------------------------------

    /** `screen` takes a picture of what the user sees. */
    internal fun attach(surface: Surface, width: Int, height: Int, pxPerDp: Float, screen: suspend () -> Bitmap? = { null }) {
        window = Window(surface, width, height, pxPerDp, screen)
        if (engine != 0L) NativeEngine.setSurface(engine, surface, width, height, pxPerDp)
    }

    /** The size of a dp has changed. A surface of another size, if there is one, follows in [attach]. */
    internal fun rescale(pxPerDp: Float) {
        val now = window ?: return
        if (now.pxPerDp == pxPerDp) return
        window = Window(now.surface, now.width, now.height, pxPerDp, now.screen)
        if (engine != 0L) NativeEngine.setPxPerDp(engine, pxPerDp)
    }

    internal fun detach(surface: Surface) {
        if (window?.surface != surface) return  // another one has already taken over
        window = null
        if (engine != 0L) NativeEngine.setSurface(engine, null, 0, 0, 1f)
    }

    internal val touch = object : Gestures.Output {
        override fun down(x: Float, y: Float) = touching { NativeEngine.touchDown(engine, x, y) }
        override fun move(x: Float, y: Float) = touching { NativeEngine.touchMove(engine, x, y) }
        override fun up(vx: Float, vy: Float, tapped: Boolean) = touching { NativeEngine.touchUp(engine, vx, vy, tapped) }
        override fun pinch(scale: Float, dx: Float, dy: Float) = touching { NativeEngine.pinch(engine, scale, dx, dy) }
    }

    private inline fun touching(action: () -> Unit) {
        if (engine == 0L) return
        action()
        watch()
    }

    // --- Following the engine -------------------------------------------------------------------

    /** Runs while the app is on screen. The caller's context must have a frame clock. */
    internal suspend fun follow(displayHz: () -> Float) {
        ready.await()
        onScreen.value = true
        try {
            coroutineScope {
                launch { followHeat(displayHz) }
                launch { followPower() }
                launch { album.follow(ui) { window?.screen?.invoke() } }
                launch {
                    while (true) {
                        read()
                        delay(100)
                    }
                }
                moving.collectLatest { on -> while (on) withFrameMillis { onFrame(SystemClock.uptimeMillis()) } }
            }
        } finally {
            onScreen.value = false
            hits.forget()
            haptics.rest()
            sound.rest()
            val params = lab?.own ?: ui.value.params
            save { it.setUpAs(ui.value, params) }
        }
    }

    private val onScreen = MutableStateFlow(false)

    private suspend fun followHeat(displayHz: () -> Float) = watchHeat(getApplication()) { status ->
        if (engine != 0L) NativeEngine.setConditions(engine, status, displayHz())
    }

    // --- Out of sight ---------------------------------------------------------------------------

    /** True from the moment something else comes in front of the app with a run going until the app is back. */
    internal val away: StateFlow<Boolean> get() = awayNow
    private val awayNow = MutableStateFlow(false)

    /** Something else comes in front of the app. False when nothing goes on that Android would have to know of. */
    internal fun leave(): Boolean {
        viewModelScope.launch { album.write(ui.value) }
        lookedAt = if (interrupted) ui.value.telemetry.hours else null
        if (interrupted) goOn()
        if (!goesOn()) {
            keep()
            return saves.value > 0
        }
        goAway()
        awayNow.value = true
        return true
    }

    /** From here the engine goes on by itself, up to the next hour at which the user wants to be asked. */
    private fun goAway() {
        val every = if (lab != null) 0 else ui.value.pauseEvery
        NativeEngine.command(engine, Command.BACKGROUND.ordinal, if (every > 0) every.toDouble() else -1.0)
    }

    /** A run that has paused out of sight goes on, still out of sight. */
    internal fun goOnAway() {
        goAway()
        goOn()
    }

    /** The app is back on screen, or Android does not let it go on without one. */
    internal fun comeBack() {
        if (!awayNow.value) return
        awayNow.value = false
        if (engine != 0L) NativeEngine.command(engine, Command.BACKGROUND.ordinal, 0.0)
        lookedAt?.let(::scrubTo)
        lookedAt = null
    }

    /** The moment of a replay, in hours, that was on screen when the app was left and that is to be there again. */
    private var lookedAt: Double? = null

    /** Whether a run goes on when the app is left. A replay only stops it as long as one looks at that. */
    internal val willGoOn: Boolean get() = interrupted || goesOn()

    /**
     * Keeps an eye on a run that goes on out of sight, with heat protection as on screen, and [report]s it every
     * second. Returns when it has ended and nothing is being saved any more.
     */
    internal suspend fun followAway(report: (SimUiState) -> Unit) = coroutineScope {
        val heat = launch { followHeat { 60f } }
        val power = launch { if (lab == null) watchPower(getApplication()) { hold(it.short) } }  // the lab has rules of its own
        try {
            while (goesOn() || saves.value > 0) {
                report(ui.value)
                delay(1000)
            }
        } finally {
            hold(false)
        }
        power.cancel()
        heat.cancel()
        keep()
        saves.first { it == 0 }
    }

    /** Holds a run just as it is, or lets it go on from there. */
    private fun hold(on: Boolean) {
        if (ui.value.waiting == on) return
        send(Command.SHARE, if (on) 0.0 else 1.0)
        ui.update { it.copy(waiting = on) }
        NativeEngine.note(if (on) "Battery low: the run waits for the charger" else "The run goes on")
    }

    /** Whether there is a run that goes on by itself. */
    internal fun goesOn(): Boolean {
        read()
        if (engine == 0L || ui.value.fatalError != null) return false
        if (lab != null) return true
        val t = ui.value.telemetry
        // Without particles the engine still waits for the GPU driver, and what the buttons asked for waits with it.
        if (t.particles == 0 || SystemClock.uptimeMillis() < expectedBy) return expected
        return t.mode == RunMode.RUNNING || t.launchPending
    }

    /** What a button has just asked for. The engine reports it a moment later, maybe after the app has been left. */
    private fun expect(going: Boolean) {
        expected = going
        expectedBy = SystemClock.uptimeMillis() + 500
    }

    private var expected = false
    private var expectedBy = 0L

    private fun onFrame(now: Long) {
        if (engine == 0L) return
        val watching = now < watchUntil
        if (watching) read()
        NativeEngine.readClock(engine, clock)
        playhead = if (clock[1] > 0) (clock[0] / clock[1]).toFloat() else 0f
        val live = ui.value.telemetry.run { mode == RunMode.RUNNING || playing }
        val sounds = live && ui.value.sound && lab == null
        val shakes = live && ui.value.haptics && lab == null
        if (sounds) sound.follow(clock[0], clock[2].toFloat()) else sound.rest()
        if (!shakes) haptics.rest()
        if (!live) hits.forget()
        else hits.take(clock) { strengths ->
            if (sounds) strengths.forEach(sound::hit)
            if (shakes) haptics.hit(strengths.max())
        }
        if (!live && !watching) moving.value = false
    }

    private fun read() {
        if (engine == 0L) return
        if (reads++ % 10 == 0 && ui.value.fatalError == null) NativeEngine.failure(engine)?.let(::giveUp)
        val s = decodeState(values, NativeEngine.read(engine, values))
        latest = s
        ui.update {
            val aimed = s.heard >= given && s.params != it.params  // changed by the slingshot
            val now = if (!aimed) it else if (lab != null) it.copy(params = s.params) else it.withCrash(s.params)
            now.copy(
                telemetry = s.telemetry,
                currentExperimentId = if (aimed) null else it.currentExperimentId,
                preview = if (s.params.scene == now.params.scene) s.preview else now.preview,
                parts = s.parts,
                chosen = s.chosen,
                taps = s.taps,
                bodies = s.bodies,
                trackedId = s.trackedId,
                bookmarks = s.bookmarks,
                shockCurve = s.shockCurve,
                camera = s.camera,
            )
        }
        if (s.telemetry.mode == RunMode.RUNNING || s.telemetry.playing) moving.value = true
        nowAndThen(s.telemetry.mode == RunMode.RUNNING)
        if (s.autoParticles > 0 && s.autoParticles != measured) {
            measured = s.autoParticles
            save { it.copy(autoParticles = s.autoParticles) }
        }
    }

    private var measured = 0
    private var latest: EngineState? = null

    /** The GPU does no more. What is recorded of a run does not depend on it, so the next start can bring that back. */
    private fun giveUp(why: String) {
        ui.update { it.copy(fatalError = why) }
        if (lab != null) return endLab()
        keep()
        viewModelScope.launch {
            saves.first { it == 0 }
            if (copy != Copy.NONE) {
                ui.update { it.copy(fatalError = "$why Your run is kept: it is there again when you open the app the next time.") }
            }
        }
    }

    /**
     * Once a minute while a run goes on, and every ten minutes in the end: notes how the phone feels, and copies the
     * run, so that a crash or an empty battery costs minutes of it and not hours.
     */
    private fun nowAndThen(running: Boolean) {
        val now = SystemClock.uptimeMillis()
        if (!running) runSince = 0
        else if (runSince == 0L || now - thenAt > ((now - runSince) / 10).coerceIn(60_000, 600_000)) {
            if (runSince == 0L) runSince = now else copyRun()
            thenAt = now
            NativeEngine.note(getApplication<Application>().heat())
        }
    }

    private var runSince = 0L
    private var thenAt = 0L

    /** Reads every frame for a moment, so that the effect of an action shows at once. */
    private fun watch() {
        watchUntil = SystemClock.uptimeMillis() + 400
        moving.value = true
    }

    private fun send(command: Command, value: Double = 0.0) {
        if (engine == 0L) return
        NativeEngine.command(engine, command.ordinal, value)
        watch()
    }

    private fun push(p: ImpactParams, picked: Boolean = false) {
        if (engine == 0L) return
        val c = p.custom
        given = NativeEngine.setParams(
            engine, p.angleDeg, p.velocity, p.massRatio, p.coreFraction, p.coolingBoost, p.seed, p.particles,
            c != null, c?.x ?: 0f, c?.y ?: 0f, c?.z ?: 0f, c?.vx ?: 0f, c?.vy ?: 0f, c?.vz ?: 0f,
            p.earthSpin, p.theiaSpin, p.shockEngine, p.realRock, p.small,
            p.bodies.flatMap { listOf(it.type.ordinal.toFloat()) + it.numbers }.toFloatArray(), picked,
        )
        watch()
    }

    private fun save(change: (AppSettings) -> AppSettings) {
        viewModelScope.launch(quietly) { store.update(change) }
    }

    // --- Actions --------------------------------------------------------------------------------

    /** What is on screen is not a saved run, or more than what was saved. */
    private fun moveOn(sameRun: Boolean = false) {
        moves++
        interrupted = false
        ui.update { it.copy(currentExperimentId = null, reopened = false) }
        if (!sameRun) dropCopy()
        else if (copy == Copy.ALL) {
            copy = Copy.EARLIER  // better than nothing until there is a newer one
            putBack()
        }
    }

    private var moves = 0

    /** For all that changes the run on screen. Nothing does while another one is about to take its place. */
    private inline fun change(sameRun: Boolean = false, action: () -> Unit) {
        if (ui.value.filing is Filing.Loading) return
        endLab()
        moveOn(sameRun)
        action()
    }

    override fun setParams(params: ImpactParams) = change { setTo(params, ui.value.sandbox) }

    override fun setUp(params: ImpactParams, sandbox: Boolean) = change {
        setTo(params, sandbox, picked = params != ui.value.params)
    }

    private fun setTo(params: ImpactParams, sandbox: Boolean, picked: Boolean = false) {
        particlesBefore = null
        ui.update { it.copy(sandbox = sandbox).withCrash(params) }
        push(params, picked)
    }

    override fun choose(body: Int) = tap { send(Command.CHOOSE, body.toDouble()) }
    override fun addBody(type: BodyType) = tap { edit(Command.ADD_BODY, type.ordinal.toDouble()) }
    override fun removeBody() = tap { edit(Command.REMOVE_BODY) }
    override fun setBodyMass(mass: Float) = edit(Command.BODY_MASS, mass.toDouble())
    override fun setBodyWay(way: Way) = tap { edit(Command.BODY_WAY, way.ordinal.toDouble()) }

    /** The engine changes the scene by itself, as with a finger on the picture, and what has come of it is read back. */
    private fun edit(command: Command, value: Double = 0.0) = change {
        particlesBefore = null
        send(command, value)
    }

    private fun set(params: ImpactParams) {
        ui.update { it.copy(params = params) }
        push(params)
    }

    override fun start() {
        press()
        change {
            if (ui.value.aiming) setAiming(false)
            expect(true)
            send(Command.START)
            save { it.setUpAs(ui.value) }
        }
    }

    override fun pause() = tap { stop() }

    /** Pauses without being felt, for the button in the notification. */
    internal fun stop(andKeep: Boolean = awayNow.value) {
        if (lab != null && andKeep) return endLab(putBack = true)  // half a crash is worth nothing to anyone
        endLab()
        expect(false)
        interrupted = false
        send(Command.PAUSE)
        if (andKeep) keep()
    }

    override fun resume() = tap { goOn() }

    private fun goOn() = change(sameRun = true) {
        expect(true)
        send(Command.RESUME)
    }

    override fun reset() = tap {
        change {
            expect(false)
            send(Command.RESET)
            val before = particlesBefore
            if (before != null) setParams(ui.value.params.copy(particles = before))
        }
    }

    override fun scrubTo(hours: Double) {
        lookBack()
        send(Command.SCRUB, hours)
    }
    override fun replay(speed: Float) = tap {
        lookBack()
        send(Command.REPLAY, speed.toDouble())
    }
    override fun stopReplay() = tap { send(Command.STOP_REPLAY) }

    override fun goLive() = tap { if (interrupted) goOn() else send(Command.GO_LIVE) }

    private fun lookBack() {
        endLab()
        if (!interrupted && goesOn()) interrupted = true
        expect(false)
    }

    /** The replay on screen has stopped a run that nobody has paused. It goes on once nobody looks back any more. */
    private var interrupted = false

    override fun branchHere() = tap {
        change(sameRun = true) {
            expect(true)
            send(Command.BRANCH)
        }
    }
    override fun setSpeed(speed: Float) = send(Command.SPEED, speed.toDouble())

    override fun setViewMode(mode: ViewMode) = tap {
        ui.update { it.copy(viewMode = mode) }
        send(Command.VIEW_MODE, mode.ordinal.toDouble())
        save { it.copy(viewMode = mode) }
    }

    override fun setOverlay(overlay: Overlay, on: Boolean) = tap {
        val overlays = if (on) ui.value.overlays + overlay else ui.value.overlays - overlay
        ui.update { it.copy(overlays = overlays) }
        send(Command.OVERLAYS, maskOf(overlays))
        save { it.copy(overlays = overlays) }
    }

    override fun setSoftness(softness: Float) {
        val stars = ui.value.params.stars
        ui.update { if (stars) it.copy(gasSoftness = softness) else it.copy(softness = softness) }
        send(if (stars) Command.GAS_SOFTNESS else Command.SOFTNESS, softness.toDouble())
        // A drag brings many of these; only where it ends needs to be remembered.
        softnessSave?.cancel()
        softnessSave = viewModelScope.launch(quietly) {
            delay(400)
            store.update { if (stars) it.copy(gasSoftness = softness) else it.copy(softness = softness) }
        }
    }

    private var softnessSave: Job? = null

    override fun setLiquidSkin(on: Boolean) = tap {
        ui.update { it.copy(liquidSkin = on) }
        send(Command.LIQUID_SKIN, if (on) 1.0 else 0.0)
        save { it.copy(liquidSkin = on) }
    }

    override fun setCutOpen(on: Boolean) = tap {
        ui.update { it.copy(cutOpen = on) }
        send(Command.CUT_OPEN, if (on) 1.0 else 0.0)
        save { it.copy(cutOpen = on) }
    }

    override fun setRealPlanets(on: Boolean) = tap {
        ui.update { it.copy(realPlanets = on) }
        send(Command.REAL_PLANETS, if (on) 1.0 else 0.0)
        save { it.copy(realPlanets = on) }
    }

    override fun setSunlight(on: Boolean) = tap {
        ui.update { it.copy(sunlight = on) }
        send(Command.SUNLIGHT, if (on) 1.0 else 0.0)
        save { it.copy(sunlight = on) }
    }

    override fun setShockInside(on: Boolean) = tap {
        ui.update { it.copy(shockInside = on) }
        send(Command.SHOCK_INSIDE, if (on) 1.0 else 0.0)
        save { it.copy(shockInside = on) }
    }

    override fun setDebrisRain(on: Boolean) = tap {
        ui.update { it.copy(debrisRain = on) }
        send(Command.DEBRIS_RAIN, if (on) 1.0 else 0.0)
        save { it.copy(debrisRain = on) }
    }

    override fun setVaporCloud(on: Boolean) = tap {
        ui.update { it.copy(vaporCloud = on) }
        send(Command.VAPOR_CLOUD, if (on) 1.0 else 0.0)
        save { it.copy(vaporCloud = on) }
    }

    override fun setFullSharpness(on: Boolean) = tap {
        ui.update { it.copy(fullSharpness = on) }
        send(Command.FULL_SHARPNESS, if (on) 1.0 else 0.0)
        save { it.copy(fullSharpness = on) }
    }

    override fun setMagmaOcean(on: Boolean) = tap {
        ui.update { it.copy(magmaOcean = on) }
        send(Command.MAGMA_OCEAN, if (on) 1.0 else 0.0)
        save { it.copy(magmaOcean = on) }
    }

    override fun setShockEngine(on: Boolean) = tap {
        if (lab != null) return@tap
        val goesOnLater = interrupted
        change(sameRun = true) {
            interrupted = goesOnLater
            set(ui.value.params.copy(shockEngine = on))
            save { it.copy(lastParams = it.lastParams.copy(shockEngine = on)) }
        }
    }

    override fun snapCamera(snap: CameraSnap) = tap { send(Command.SNAP, snap.ordinal.toDouble()) }
    override fun track(bodyId: Int) = tap { send(Command.TRACK, bodyId.toDouble()) }

    override fun setAiming(on: Boolean) = tap {
        ui.update { it.copy(aiming = on) }
        send(Command.AIMING, if (on) 1.0 else 0.0)
    }

    override fun setAimTool(tool: AimTool) = tap {
        ui.update { it.copy(aimTool = tool) }
        send(Command.AIM_TOOL, tool.ordinal.toDouble())
    }

    override fun setAimPlane(plane: AimPlane) = tap {
        ui.update { it.copy(aimPlane = plane) }
        send(Command.AIM_PLANE, plane.ordinal.toDouble())
    }

    override fun setSound(on: Boolean) = tap {
        ui.update { it.copy(sound = on) }
        if (!on) sound.rest()
        save { it.copy(sound = on) }
    }

    override fun setPauseEvery(hours: Int) = tap {
        ui.update { it.copy(pauseEvery = hours) }
        save { it.copy(pauseEvery = hours) }
    }

    override fun setHaptics(on: Boolean) {
        ui.update { it.copy(haptics = on) }
        if (on) haptics.click() else haptics.rest()
        save { it.copy(haptics = on) }
    }

    override fun saveExperiment(name: String) = tap {
        if (engine == 0L || ui.value.filing != null) return@tap
        stop(andKeep = false)  // whatever was reported last: a run that goes on would no longer be the saved one
        val captured = NativeEngine.captureRun(engine, present = true)  // now, whatever is tapped next
        val saved = moves
        filing(Filing.Saving(0f)) {
            val draft = io { runs.draft() }
            val numbers = DoubleArray(values.size)
            val count = io { NativeEngine.readRun(captured, numbers) }
            val run = if (count == 0) null else decodeState(numbers, count).let { s ->
                Experiment(
                    id = 0,
                    name = name,
                    savedAtMillis = System.currentTimeMillis(),
                    params = s.params,
                    particles = s.telemetry.particles,
                    hours = s.runHours,
                    branchedAtHours = s.telemetry.branchedAtHours.takeIf { it >= 0 },
                    outcome = s.runOutcome,
                    shockShare = s.telemetry.shockShare,
                )
            }
            val progress = viewModelScope.launch {
                while (true) {
                    ui.update { it.copy(filing = Filing.Saving(NativeEngine.writeProgress())) }
                    delay(100)
                }
            }
            val result = RunFile.entries[io { NativeEngine.writeRun(captured, draft.path, Long.MAX_VALUE) }]
            progress.cancel()
            if (result == RunFile.OK && run != null) {
                val id = io { runs.add(run, draft) }
                if (moves == saved) {
                    ui.update { it.copy(currentExperimentId = id) }
                    dropCopy()
                }
            }
            result
        }
    }

    override fun loadExperiment(id: Long) = tap {
        val run = ui.value.experiments.firstOrNull { it.id == id } ?: return@tap
        if (ui.value.filing != null) return@tap
        if (run.fileBytes == 0L) {
            expect(false)
            send(Command.RESET)
            // The count it really ran with: "automatic" may mean another number by now.
            setUp(run.params.copy(particles = run.particles), sandbox = false)
            return@tap
        }
        open(runs.file(id), id)
    }

    private fun open(file: File, id: Long, byItself: Boolean = false) = filing(Filing.Loading(id)) { engine ->
        endLab()
        expect(false)
        val result = RunFile.entries[io { NativeEngine.openRun(engine, file.path) }]
        if (result == RunFile.OK) {
            particlesBefore = null
            if (!byItself) ui.update { it.copy(sandbox = false) }  // its own kind of page tells best what it is
            read()
            moveOn()
            if (id == KEPT) {
                copy = Copy.ALL
                viewModelScope.launch {
                    delay(10_000)  // by then it has not crashed the app
                    putBack()
                }
            }
            ui.update {
                it.copy(currentExperimentId = id.takeIf { it != KEPT && it !in deleted }, reopened = byItself, aiming = false)
            }
            watch()
        }
        result
    }

    /** Android may end an app that is out of sight and does nothing, so what is on screen is put aside before. */
    private fun keep() {
        val e = engine
        if (!keepable) return
        val now = moves
        savesNow.update { it + 1 }
        viewModelScope.launch {
            withContext(NonCancellable) {
                // Unless it has gone on or was saved or the app closed while another run was still being written.
                files.withLock { if (keepable && now == moves) putAside(e) }
                savesNow.update { it - 1 }
            }
        }
    }

    /** Copies a run that goes on, without holding it up. */
    private fun copyRun() {
        viewModelScope.launch {
            withContext(NonCancellable) { files.withLock { if (keepable) putAside(engine, Copy.EARLIER) } }
        }
    }

    /** Writes the run of engine [e] to a file of its own, where [begin] finds it. Only for holders of [files]. */
    private suspend fun putAside(e: Long, what: Copy = Copy.ALL) {
        val now = moves
        val captured = NativeEngine.captureRun(e, present = what == Copy.ALL)
        val draft = io { runs.draft() }
        val most = if (what == Copy.ALL) Long.MAX_VALUE else EARLIER_BYTES
        val result = RunFile.entries[io { NativeEngine.writeRun(captured, draft.path, most) }]
        if (result == RunFile.OK && now == moves && io { runs.keep(draft) }) copy = what else io { draft.delete() }
        NativeEngine.note("Kept for the next start, $what: $result")
    }

    /** The copy is of no use any more: another run is on screen, or this one is saved. It can take gigabytes. */
    private fun dropCopy() {
        if (copy == Copy.NONE) return
        copy = Copy.NONE
        viewModelScope.launch { files.withLock { io { runs.dropKept() } } }
    }

    /** Opening the copy has not crashed the app, so the next start may do it again. */
    private fun putBack() {
        viewModelScope.launch { files.withLock { if (copy != Copy.NONE) io { runs.putKeptBack() } } }
    }

    private var copy = Copy.NONE
    private val unsaved: Boolean get() = ui.value.run { currentExperimentId == null && telemetry.mode != RunMode.STAGED } && lab == null
    private val keepable: Boolean get() = engine != 0L && copy != Copy.ALL && unsaved

    /** Does [work] on the file of a run unless one is being worked on already, and shows for a while why it failed. */
    private fun filing(what: Filing, work: suspend (engine: Long) -> RunFile) {
        val e = engine
        if (e == 0L || ui.value.filing != null) return
        problemShown?.cancel()
        ui.update { it.copy(filing = what, fileProblem = null) }
        val began = SystemClock.uptimeMillis()
        val more = if (what is Filing.Saving) 1 else 0
        savesNow.update { it + more }
        viewModelScope.launch {
            // Closing the app must not leave half a run behind.
            val result = withContext(NonCancellable) {
                files.withLock {
                    try {
                        work(e)
                    } catch (failure: Exception) {
                        NativeEngine.note("Saved runs: $failure")
                        RunFile.FAILED
                    }
                }
            }
            savesNow.update { it - more }
            NativeEngine.note("$what: $result after ${(SystemClock.uptimeMillis() - began) / 1000.0} s")
            ui.update { it.copy(filing = null) }
            fileProblem(what, result)?.let(::show)
        }
    }

    /** Tells of a problem for a while. */
    private fun show(problem: String) {
        problemShown?.cancel()
        ui.update { it.copy(fileProblem = problem) }
        problemShown = viewModelScope.launch {
            onScreen.first { it }  // out of sight it would pass unread
            delay(10_000)
            ui.update { it.copy(fileProblem = null) }
        }
    }

    private var problemShown: Job? = null

    private suspend fun <T> io(work: suspend () -> T): T = withContext(Dispatchers.IO) { work() }

    override fun renameExperiment(id: Long, name: String) {
        viewModelScope.launch(quietly) { runs.rename(id, name) }
    }

    /** A run may be on its way onto the screen when it is deleted. */
    private val deleted = HashSet<Long>()

    override fun deleteExperiment(id: Long) {
        deleted += id
        if (ui.value.currentExperimentId == id) moveOn()
        viewModelScope.launch(quietly) { withContext(NonCancellable) { io { runs.delete(id) } } }
    }

    // --- Night lab ------------------------------------------------------------------------------

    /** The lab at work, the planets it lets crash, and what it has to put back when it ends. */
    private class Lab(val own: ImpactParams, val world: ImpactParams, val ownPace: Float, val withoutCharger: Boolean) {
        var work: Job? = null
    }

    private var lab: Lab? = null

    /** The user's own choice while a run of the lab, with few particles, is still on screen. */
    private var particlesBefore: Int? = null

    override fun markLabCell(cell: LabCell) = tap {
        if (lab == null) ui.update { it.copy(lab = it.lab.run { copy(marked = if (cell in marked) marked - cell else marked + cell) }) }
    }

    override fun startLab(withoutCharger: Boolean) = tap {
        val now = ui.value
        val power = now.lab.power
        if (engine == 0L || now.fatalError != null || now.filing != null || lab != null || power == null) return@tap
        if (power.holdsBack(withoutCharger) != null) return@tap
        moveOn()
        if (now.aiming) setAiming(false)
        expect(false)
        send(Command.SPEED, FULL_SPEED)
        NativeEngine.note("Night lab begins, ${power.percent} %, ${if (power.plugged) "charger" else "no charger"}")
        val begun = Lab(now.params, now.labWorld, now.telemetry.speed, withoutCharger)
        lab = begun
        val plan = NightLab.plan(now.lab.marked, NightLab.map(now.lab.crashes, begun.world))
        ui.update { it.copy(lab = it.lab.copy(left = plan.size)) }
        supply()
        begun.work = viewModelScope.launch {
            try {
                coroutineScope {
                    val power = launch { followPower() }
                    for (cell in plan) crash(begun, cell)
                    power.cancel()
                }
                begun.work = null  // ends here by itself
                endLab(putBack = true)
            } catch (end: CancellationException) {
                throw end
            } catch (failure: Exception) {
                NativeEngine.note("Night lab: $failure")
                endLab(putBack = true)
                show("The night lab stopped: its result could not be stored")
            }
        }
    }

    override fun stopLab() = tap { endLab(putBack = true) }

    /**
     * Whoever takes the run on screen into their own hands ends the lab, whose crash is an ordinary run from then on.
     * With [putBack] the settings from before the lab take its place.
     */
    private fun endLab(putBack: Boolean = false) {
        val ended = lab ?: return
        lab = null
        ended.work?.cancel()
        ui.update { it.copy(lab = it.lab.copy(running = null, waiting = null, left = 0)) }
        send(Command.SHARE, 1.0)
        send(Command.SPEED, ended.ownPace.toDouble())
        NativeEngine.note("Night lab ends")
        if (putBack) {
            expect(false)
            send(Command.RESET)
            set(ended.own)
        } else {
            particlesBefore = ended.own.particles
        }
    }

    override fun openLabCell(cell: LabCell) = tap {
        val world = lab?.world ?: ui.value.labWorld
        change {
            expect(false)
            send(Command.RESET)
            setParams(NightLab.params(world, cell, round = 0).copy(particles = particlesBefore ?: world.particles))
        }
    }

    private suspend fun followPower() = watchPower(getApplication()) { power ->
        ui.update { it.copy(lab = it.lab.copy(power = power)) }
        supply()
    }

    /**
     * Gives the lab the phone's power or takes it away, in whatever it is doing: the engine holds planets that settle and
     * a run on its way just the same, and goes on from there.
     */
    private fun supply() {
        val why = ui.value.lab.power?.holdsBack((lab ?: return).withoutCharger)
        send(Command.SHARE, if (why == null) NightLab.GPU_SHARE else 0.0)
        ui.update { it.copy(lab = it.lab.copy(waiting = why)) }
    }

    /** One crash of the lab, from the planets to its result in the database. */
    private suspend fun crash(lab: Lab, cell: LabCell) {
        val done = NightLab.map(ui.value.lab.crashes, lab.world)
        val params = NightLab.params(lab.world, cell, round = done[cell]?.crashes ?: 0)
        ui.update { it.copy(lab = it.lab.copy(running = cell)) }
        send(Command.RESET)
        engineIs { it.mode == RunMode.STAGED && !it.launchPending }
        set(params)
        send(Command.START)
        var seconds = 0.0
        var then = SystemClock.elapsedRealtime()
        engineIs { it.mode == RunMode.RUNNING }
        while (true) {
            if (ui.value.lab.waiting != null) {
                ui.first { it.lab.waiting == null }
                then = SystemClock.elapsedRealtime()
            }
            val now = SystemClock.elapsedRealtime()
            seconds += (now - then) / 1000.0
            then = now
            read()
            val s = latest ?: continue
            val fate = NightLab.fate(s.bodies, params)
            // It pauses by itself when the GPU has given up.
            if (NightLab.judged(s.runHours, fate, s.bookmarks) || s.telemetry.mode != RunMode.RUNNING) {
                val known = ui.value.lab.crashes.size
                withContext(NonCancellable) { labRuns.add(LabCrash(params, s.runHours, seconds, s.runOutcome, fate)) }
                NativeEngine.note(
                    "Night lab: ${params.angleDeg} degrees at ${params.velocity}, seed ${params.seed}, ${s.runHours} h in $seconds s: " +
                        "disk ${s.runOutcome.diskMassLunar}, $fate",
                )
                ui.first { it.lab.crashes.size > known }
                ui.update { it.copy(lab = it.lab.copy(marked = it.lab.marked - cell, left = it.lab.left - 1)) }
                return
            }
            delay(1000)
        }
    }

    /** Waits until the engine reports what it was asked for. */
    private suspend fun engineIs(so: (Telemetry) -> Boolean) {
        while (true) {
            read()
            if (so(ui.value.telemetry)) return
            delay(50)
        }
    }

    override fun copyReport() = tap {
        val app = getApplication<Application>()
        viewModelScope.launch {
            val text = io { app.report() }
            app.getSystemService(ClipboardManager::class.java).setPrimaryClip(ClipData.newPlainText("Theia Impact 3D", text))
            NativeEngine.note("Report copied, ${text.length} characters")
        }
    }

    override fun setAlbum(on: Boolean) = tap { if (on) placeWanted.trySend(Unit) else viewModelScope.launch { album.close() } }

    /** Null when the user has not picked any. */
    internal fun placeAlbum(place: Uri?) {
        if (place == null) return
        viewModelScope.launch {
            album.moveTo(place)
            album.write(ui.value)
        }
    }

    override fun setCovered(area: Covered) {
        covered = area
        if (engine != 0L) pushCovered()
    }

    private fun pushCovered() = covered.run {
        NativeEngine.setInsets(
            engine, left.toFloat(), top.toFloat(), right.toFloat(), bottom.toFloat(), cornerRight.toFloat(), cornerBottom.toFloat(),
            namesLeft.toFloat(), namesBottom.toFloat(),
        )
    }

    private inline fun tap(action: () -> Unit) {
        if (ui.value.haptics) haptics.tick()
        action()
    }

    private fun press() {
        if (ui.value.haptics) haptics.click()
    }
}

/** What to tell when working on the file of a run went wrong; null when it did not. */
internal fun fileProblem(what: Filing, result: RunFile): String? = when (result) {
    RunFile.OK -> null
    RunFile.NO_ROOM -> "Not saved: too little free storage"
    RunFile.UNREADABLE -> "Not opened: the file of this run is damaged"
    RunFile.FAILED -> if (what is Filing.Saving) "Not saved: the file could not be written" else "Not opened: the file could not be read"
}

/** Bit n stands for the overlay with ordinal n. */
internal fun maskOf(overlays: Set<Overlay>): Double = overlays.sumOf { 1 shl it.ordinal }.toDouble()

/** What the next start of the app finds set up. */
private fun AppSettings.setUpAs(state: SimUiState, params: ImpactParams = state.params) =
    copy(lastParams = params, own = state.own, sandbox = state.sandbox, ownRock = state.ownRock)
