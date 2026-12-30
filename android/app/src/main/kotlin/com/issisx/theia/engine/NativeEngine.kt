package com.issisx.theia.engine

import android.view.Surface

/**
 * The C++ engine (cpp/jni/bridge.cpp). Commands are queued for its render thread and return at
 * once. [setSurface] waits until the previous surface is no longer in use. [readRun],
 * [writeRun] and [openRun] wait until all is done, so they are not for the main thread.
 */
internal object NativeEngine {
    /** The order is part of the native contract. */
    enum class Command {
        START, PAUSE, RESUME, RESET, SCRUB, REPLAY, STOP_REPLAY, GO_LIVE, BRANCH, SPEED, VIEW_MODE, OVERLAYS, SNAP, TRACK,
        AIMING, AIM_TOOL, AIM_PLANE, SOFTNESS, BACKGROUND, LIQUID_SKIN, CUT_OPEN, SHARE, SHOCK_INSIDE, DEBRIS_RAIN,
        REAL_PLANETS, SUNLIGHT, VAPOR_CLOUD, MAGMA_OCEAN, SANDBOX, CHOOSE, ADD_BODY, REMOVE_BODY, BODY_MASS, BODY_WAY,
        FULL_SHARPNESS, GAS_SOFTNESS,
    }

    /** What became of the file of a saved run. The order is part of the native contract. */
    enum class RunFile { OK, NO_ROOM, UNREADABLE, FAILED }

    init {
        System.loadLibrary("theia")
    }

    /** From now on every line of the log also goes into [file], which never grows large. */
    external fun keepNotes(file: String)

    /** Adds a line to the log. */
    external fun note(line: String)

    /**
     * [autoParticles] is the count measured for this device earlier, 0 to measure it. Recordings that are too large
     * for memory go into [cacheFolder], and [codeFolder] keeps what the GPU driver has translated, so that only the
     * first start waits for it.
     */
    external fun create(autoParticles: Int, cacheFolder: String, codeFolder: String): Long
    external fun destroy(engine: Long)
    external fun setSurface(engine: Long, surface: Surface?, width: Int, height: Int, pxPerDp: Float)

    /** Why the GPU cannot run the simulator, or null while it can. */
    external fun failure(engine: Long): String?

    /** Fills [out] for [decodeState] and returns how many values the state has. */
    external fun read(engine: Long, out: DoubleArray): Int

    /** Shown hours, recorded hours, force of the shock fronts now, and for [Hits] their number and the last strengths. */
    external fun readClock(engine: Long, out: DoubleArray)

    /**
     * With [picked] it is another scene from the list, which every camera shows whole, and not the same with a slider moved. Returns
     * the number of this command. The engine has the settings once [EngineState.heard] gets there.
     */
    external fun setParams(
        engine: Long,
        angle: Float, velocity: Float, massRatio: Float, coreFraction: Float, cooling: Float,
        seed: Long, particles: Int,
        custom: Boolean, x: Float, y: Float, z: Float, vx: Float, vy: Float, vz: Float,
        earthSpin: Float, theiaSpin: Float, shockEngine: Boolean, realRock: Boolean, small: Boolean,
        bodies: FloatArray, picked: Boolean,
    ): Long

    external fun command(engine: Long, code: Int, value: Double)

    /**
     * Captures the whole run for exactly one [writeRun], as it is after all commands so far and before all that come
     * later. It ends with the [present] moment, for which the picture stops briefly, or else with the last recorded one.
     */
    external fun captureRun(engine: Long, present: Boolean): Long

    /** [read] for the state in which a run was captured; 0 when there was no run. */
    external fun readRun(run: Long, out: DoubleArray): Int

    /**
     * Writes a captured run to [path] and lets go of it. If that takes more than [mostBytes], it leaves out moments
     * evenly. Returns the ordinal of a [RunFile].
     */
    external fun writeRun(run: Long, path: String, mostBytes: Long): Int

    /** How much of that is done, 0..1. */
    external fun writeProgress(): Float

    /** Puts the run from [path] in place of the present one, paused where it was left. Returns the ordinal of a [RunFile]. */
    external fun openRun(engine: Long, path: String): Int
    external fun setInsets(
        engine: Long, left: Float, top: Float, right: Float, bottom: Float, cornerRight: Float, cornerBottom: Float,
        namesLeft: Float, namesBottom: Float,
    )

    /** Android can change the size of a dp and leave the surface as it is. */
    external fun setPxPerDp(engine: Long, pxPerDp: Float)
    external fun touchDown(engine: Long, x: Float, y: Float)
    external fun touchMove(engine: Long, x: Float, y: Float)

    /** Velocity in pixels per second. */
    external fun touchUp(engine: Long, vx: Float, vy: Float, tapped: Boolean)
    external fun pinch(engine: Long, scale: Float, dx: Float, dy: Float)

    external fun setConditions(engine: Long, thermalStatus: Int, displayHz: Float)

    /** ARGB of a view's color scale at [position] 0..1. One view more than there are is the heat of a star's gas. */
    external fun legendColor(viewMode: Int, position: Float, iron: Boolean): Int
}
