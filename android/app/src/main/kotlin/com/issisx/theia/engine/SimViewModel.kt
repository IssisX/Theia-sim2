package com.issisx.theia.engine

import android.app.Application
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
import com.issisx.theia.data.SettingsStore
import com.issisx.theia.engine.NativeEngine.Command
import com.issisx.theia.model.AimPlane
import com.issisx.theia.model.AimTool
import com.issisx.theia.model.CameraSnap
import com.issisx.theia.model.Covered
import com.issisx.theia.model.Experiment
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.Overlay
import com.issisx.theia.model.RunMode
import com.issisx.theia.model.SimActions
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.ViewMode
import kotlin.concurrent.thread
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.Job
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch

/**
 * Owns the native engine. Lives as long as the app's process and not only as long as its window, so that a run
 * outlives folding, rotation and trips to other apps, even when Android takes the window apart meanwhile.
 * Main thread only.
 */
class SimViewModel(app: Application) : AndroidViewModel(app), SimActions {
    private class Window(val surface: Surface, val width: Int, val height: Int, val pxPerDp: Float)

    private val store = SettingsStore(app)
    private val runs = ExperimentRepository(app)
    private val haptics = Haptics(app)

    private var engine = 0L
    private val ready = CompletableDeferred<Unit>()
    private var window: Window? = null
    private var covered = Covered()

    private val values = DoubleArray(4096)  // as many as the bridge ever writes
    private val clock = DoubleArray(5)
    private var reads = 0
    private var latest: EngineState? = null

    /** Settings the engine has not reported back yet; until then its older ones are ignored. */
    private var unconfirmed: ImpactParams? = null
    private var confirmBy = 0L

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
                it.copy(
                    params = saved.lastParams, viewMode = saved.viewMode, overlays = saved.overlays,
                    softness = saved.softness, haptics = saved.haptics,
                )
            }
            engine = NativeEngine.create(saved.autoParticles, app.cacheDir.path)
            send(Command.VIEW_MODE, saved.viewMode.ordinal.toDouble())
            send(Command.OVERLAYS, maskOf(saved.overlays))
            send(Command.SOFTNESS, saved.softness.toDouble())
            push(saved.lastParams)
            pushCovered()
            window?.run { NativeEngine.setSurface(engine, surface, width, height, pxPerDp) }
            ready.complete(Unit)
        }
        viewModelScope.launch {
            runs.experiments.collect { list -> ui.update { it.copy(experiments = list) } }
        }
    }

    override fun onCleared() {
        val closing = engine
        engine = 0
        haptics.rest()
        // Waits for the GPU to finish, which must not hold up the screen.
        if (closing != 0L) thread(name = "theia-close") { NativeEngine.destroy(closing) }
    }

    // --- The picture ----------------------------------------------------------------------------

    internal fun attach(surface: Surface, width: Int, height: Int, pxPerDp: Float) {
        window = Window(surface, width, height, pxPerDp)
        if (engine != 0L) NativeEngine.setSurface(engine, surface, width, height, pxPerDp)
    }

    internal fun detach(surface: Surface) {
        if (window?.surface != surface) return  // another one has already taken over
        window = null
        if (engine != 0L) NativeEngine.setSurface(engine, null, 0, 0, 1f)
    }

    internal val touch = object : Gestures.Output {
        override fun down(x: Float, y: Float) = touching { NativeEngine.touchDown(engine, x, y) }
        override fun move(x: Float, y: Float) = touching { NativeEngine.touchMove(engine, x, y) }
        override fun up(vx: Float, vy: Float) = touching { NativeEngine.touchUp(engine, vx, vy) }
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
        try {
            coroutineScope {
                launch { followHeat(displayHz) }
                launch {
                    while (true) {
                        read()
                        delay(100)
                    }
                }
                moving.collectLatest { on -> while (on) withFrameMillis { onFrame(SystemClock.uptimeMillis()) } }
            }
        } finally {
            haptics.rest()
            save { it.copy(lastParams = ui.value.params) }
        }
    }

    private suspend fun followHeat(displayHz: () -> Float) = watchHeat(getApplication()) { status, headroom ->
        if (engine != 0L) NativeEngine.setConditions(engine, status, headroom, displayHz())
    }

    // --- Out of sight ---------------------------------------------------------------------------

    /** True from the moment the app leaves the screen with a run going until it is back. */
    internal val away: StateFlow<Boolean> get() = awayNow
    private val awayNow = MutableStateFlow(false)

    /** The app leaves the screen. False when there is no run that should go on. */
    internal fun leave(): Boolean {
        read()
        if (!goingOn()) return false
        NativeEngine.command(engine, Command.BACKGROUND.ordinal, 1.0)
        awayNow.value = true
        return true
    }

    /** The app is back on screen, or Android does not let it go on without one. */
    internal fun comeBack() {
        if (!awayNow.value) return
        awayNow.value = false
        if (engine != 0L) NativeEngine.command(engine, Command.BACKGROUND.ordinal, 0.0)
    }

    /**
     * Keeps an eye on a run that goes on out of sight: heat protection as on screen, and [report] gets the
     * simulated hours. Returns when the run has ended by itself, was paused, or cannot go on.
     */
    internal suspend fun followAway(report: (hours: Double) -> Unit) = coroutineScope {
        val heat = launch { followHeat { 60f } }
        while (true) {
            read()
            if (!goingOn()) break
            report(ui.value.telemetry.hours)
            delay(1000)
        }
        heat.cancel()
    }

    private fun goingOn(): Boolean {
        if (engine == 0L || ui.value.fatalError != null) return false
        if (SystemClock.uptimeMillis() < expectedBy) return expected
        return ui.value.telemetry.run { mode == RunMode.RUNNING || launchPending }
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
        if (live && ui.value.haptics) haptics.follow(now, clock[2].toFloat(), clock[3].toInt(), clock[4].toFloat())
        else haptics.rest()
        if (!live && !watching) moving.value = false
    }

    private fun read() {
        if (engine == 0L) return
        if (reads++ % 10 == 0) NativeEngine.failure(engine)?.let { why -> ui.update { it.copy(fatalError = why) } }
        val s = decodeState(values, NativeEngine.read(engine, values))
        latest = s
        if (unconfirmed == s.params || SystemClock.uptimeMillis() > confirmBy) unconfirmed = null
        ui.update {
            val aimed = unconfirmed == null && s.params != it.params  // changed by the slingshot
            it.copy(
                telemetry = s.telemetry,
                params = if (aimed) s.params else it.params,
                currentExperimentId = if (aimed) null else it.currentExperimentId,
                preview = s.preview,
                bodies = s.bodies,
                trackedId = s.trackedId,
                bookmarks = s.bookmarks,
                shockCurve = s.shockCurve,
                camera = s.camera,
            )
        }
        if (s.telemetry.mode == RunMode.RUNNING || s.telemetry.playing) moving.value = true
        if (s.autoParticles > 0 && s.autoParticles != measured) {
            measured = s.autoParticles
            save { it.copy(autoParticles = s.autoParticles) }
        }
    }

    private var measured = 0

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

    private fun push(p: ImpactParams) {
        if (engine == 0L) return
        unconfirmed = p
        confirmBy = SystemClock.uptimeMillis() + 500
        val c = p.custom
        NativeEngine.setParams(
            engine, p.angleDeg, p.velocity, p.massRatio, p.coreFraction, p.coolingBoost, p.seed, p.particles,
            c != null, c?.x ?: 0f, c?.y ?: 0f, c?.z ?: 0f, c?.vx ?: 0f, c?.vy ?: 0f, c?.vz ?: 0f,
        )
        watch()
    }

    private fun save(change: (AppSettings) -> AppSettings) {
        viewModelScope.launch { store.update(change) }
    }

    // --- Actions --------------------------------------------------------------------------------

    override fun setParams(params: ImpactParams) {
        ui.update { it.copy(params = params, currentExperimentId = null) }
        push(params)
    }

    override fun start() {
        press()
        if (ui.value.aiming) setAiming(false)
        expect(true)
        send(Command.START)
        save { it.copy(lastParams = ui.value.params) }
    }

    override fun pause() = tap { stop() }

    /** Pauses without being felt, for the button in the notification. */
    internal fun stop() {
        expect(false)
        send(Command.PAUSE)
    }

    override fun resume() = tap {
        ui.update { it.copy(currentExperimentId = null) }  // from here on it is more than what was saved
        expect(true)
        send(Command.RESUME)
    }
    override fun reset() = tap {
        expect(false)
        send(Command.RESET)
    }

    override fun scrubTo(hours: Double) = send(Command.SCRUB, hours)
    override fun replay(speed: Float) = tap { send(Command.REPLAY, speed.toDouble()) }
    override fun stopReplay() = tap { send(Command.STOP_REPLAY) }
    override fun goLive() = tap { send(Command.GO_LIVE) }
    override fun branchHere() = tap {
        ui.update { it.copy(currentExperimentId = null) }
        expect(true)
        send(Command.BRANCH)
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
        ui.update { it.copy(softness = softness) }
        send(Command.SOFTNESS, softness.toDouble())
        // A drag brings many of these; only where it ends needs to be remembered.
        softnessSave?.cancel()
        softnessSave = viewModelScope.launch {
            delay(400)
            store.update { it.copy(softness = softness) }
        }
    }

    private var softnessSave: Job? = null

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

    override fun setHaptics(on: Boolean) {
        ui.update { it.copy(haptics = on) }
        if (on) haptics.click() else haptics.rest()
        save { it.copy(haptics = on) }
    }

    override fun saveExperiment(name: String) = tap {
        val s = latest ?: return@tap
        val run = Experiment(
            id = 0,
            name = name,
            savedAtMillis = System.currentTimeMillis(),
            params = ui.value.params,
            particles = s.telemetry.particles,
            hours = s.runHours,
            branchedAtHours = s.telemetry.branchedAtHours.takeIf { it >= 0 },
            outcome = s.runOutcome,
        )
        viewModelScope.launch {
            val id = runs.save(run)
            ui.update { it.copy(currentExperimentId = id) }
        }
    }

    override fun loadExperiment(id: Long) = tap {
        val run = ui.value.experiments.firstOrNull { it.id == id } ?: return@tap
        send(Command.RESET)
        // The count it really ran with: "automatic" may mean another number by now.
        val params = run.params.copy(particles = run.particles)
        ui.update { it.copy(params = params, currentExperimentId = id) }
        push(params)
    }

    override fun renameExperiment(id: Long, name: String) {
        viewModelScope.launch { runs.rename(id, name) }
    }

    override fun deleteExperiment(id: Long) {
        if (ui.value.currentExperimentId == id) ui.update { it.copy(currentExperimentId = null) }
        viewModelScope.launch { runs.delete(id) }
    }

    override fun setCovered(area: Covered) {
        covered = area
        if (engine != 0L) pushCovered()
    }

    private fun pushCovered() = covered.run {
        NativeEngine.setInsets(
            engine, left.toFloat(), top.toFloat(), right.toFloat(), bottom.toFloat(), cornerRight.toFloat(), cornerBottom.toFloat(),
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

/** Bit n stands for the overlay with ordinal n. */
internal fun maskOf(overlays: Set<Overlay>): Double = overlays.sumOf { 1 shl it.ordinal }.toDouble()
