package com.issisx.theia.engine

import android.view.Surface

/**
 * The C++ engine (cpp/jni/bridge.cpp). Commands are queued for its render thread and return at
 * once; only [setSurface] waits, until the previous surface is no longer in use.
 */
internal object NativeEngine {
    /** The order is part of the native contract. */
    enum class Command {
        START, PAUSE, RESUME, RESET, SCRUB, REPLAY, STOP_REPLAY, GO_LIVE, BRANCH, SPEED, VIEW_MODE, OVERLAYS, SNAP, TRACK,
        AIMING, AIM_TOOL, AIM_PLANE, SOFTNESS, BACKGROUND,
    }

    init {
        System.loadLibrary("theia")
    }

    /**
     * [autoParticles] is the count measured for this device earlier, 0 to measure it. Recordings that are too large
     * for memory go into [cacheFolder].
     */
    external fun create(autoParticles: Int, cacheFolder: String): Long
    external fun destroy(engine: Long)
    external fun setSurface(engine: Long, surface: Surface?, width: Int, height: Int, pxPerDp: Float)

    /** Why the GPU cannot run the simulator, or null while it can. */
    external fun failure(engine: Long): String?

    /** Fills [out] for [decodeState] and returns how many values the state has. */
    external fun read(engine: Long, out: DoubleArray): Int

    /** Shown hours, recorded hours, shock level 0..1, number of collisions so far, strength of the last one. */
    external fun readClock(engine: Long, out: DoubleArray)

    external fun setParams(
        engine: Long,
        angle: Float, velocity: Float, massRatio: Float, coreFraction: Float, cooling: Float,
        seed: Long, particles: Int,
        custom: Boolean, x: Float, y: Float, z: Float, vx: Float, vy: Float, vz: Float,
    )

    external fun command(engine: Long, code: Int, value: Double)
    external fun setInsets(
        engine: Long, left: Float, top: Float, right: Float, bottom: Float, cornerRight: Float, cornerBottom: Float,
    )
    external fun touchDown(engine: Long, x: Float, y: Float)
    external fun touchMove(engine: Long, x: Float, y: Float)

    /** Velocity in pixels per second. */
    external fun touchUp(engine: Long, vx: Float, vy: Float)
    external fun pinch(engine: Long, scale: Float, dx: Float, dy: Float)

    /** [thermalHeadroom] is 0 when unknown. */
    external fun setConditions(engine: Long, thermalStatus: Int, thermalHeadroom: Float, displayHz: Float)

    /** ARGB of a view's color scale at [position] 0..1. */
    external fun legendColor(viewMode: Int, position: Float, iron: Boolean): Int
}
