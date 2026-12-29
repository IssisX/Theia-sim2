package com.issisx.theia.engine

import com.issisx.theia.model.ApproachPreview
import com.issisx.theia.model.Body
import com.issisx.theia.model.BodyKind
import com.issisx.theia.model.Bookmark
import com.issisx.theia.model.CameraSnap
import com.issisx.theia.model.CustomLaunch
import com.issisx.theia.model.EventKind
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.Meeting
import com.issisx.theia.model.OutcomeMetrics
import com.issisx.theia.model.Part
import com.issisx.theia.model.PlacedBody
import com.issisx.theia.model.RunMode
import com.issisx.theia.model.ShockShare
import com.issisx.theia.model.Telemetry
import com.issisx.theia.model.Way
import com.issisx.theia.model.bodyName

/** One reading of the native engine. */
internal data class EngineState(
    val telemetry: Telemetry,
    /** The whole run so far, whatever moment is on screen. */
    val runHours: Double,
    val runOutcome: OutcomeMetrics,
    /** The number of the last command that the engine had done by then. */
    val heard: Long,
    val params: ImpactParams,
    /** Particle count measured for this device, 0 until then. */
    val autoParticles: Int,
    val preview: ApproachPreview,
    val parts: List<Part>,
    val chosen: Int,
    val taps: Int,
    val trackedId: Int,
    val camera: CameraSnap,
    val bodies: List<Body>,
    val bookmarks: List<Bookmark>,
    val shockCurve: List<Float>,
)

/** Reads the first [count] values in the order in which write() in bridge.cpp puts them down. */
internal fun decodeState(values: DoubleArray, count: Int): EngineState {
    var at = 0
    fun next() = values[at++]
    fun int() = next().toInt()
    fun float() = next().toFloat()
    fun flag() = next() != 0.0

    class Outcome(
        val planetMass: Double, val planetRadius: Double, val rocheLimit: Double, val diskMassLunar: Double,
        val diskIronPct: Double, val escapingPct: Double, val moonSeedMassLunar: Double, val peakTempK: Double,
        val wholePct: Double, val swallowedPct: Double,
    )
    fun outcome() = Outcome(next(), next(), next(), next(), next(), next(), next(), next(), next(), next())

    val mode = RunMode.entries[int()]
    val hours = next()
    val endHours = next()
    val settling = float()
    val launchPending = flag()
    val playing = flag()
    val energyDrift = next()
    val momentumDrift = next()
    val angularMomentum = next()
    val maxSpeed = next()
    val vapor = next()
    val melt = next()
    val shown = outcome()
    val telemetry = Telemetry(
        mode = mode,
        hours = hours,
        endHours = endHours,
        settling = settling,
        launchPending = launchPending,
        energyDriftPct = energyDrift,
        angularMomentumDriftPct = momentumDrift,
        angularMomentum = angularMomentum,
        peakTempK = shown.peakTempK,
        maxSpeedKms = maxSpeed,
        vaporPct = vapor,
        meltPct = melt,
        escapingPct = shown.escapingPct,
        diskMassLunar = shown.diskMassLunar,
        diskIronPct = shown.diskIronPct,
        moonSeedMassLunar = shown.moonSeedMassLunar,
        planetMass = shown.planetMass,
        planetRadius = shown.planetRadius,
        rocheLimit = shown.rocheLimit,
        wholePct = shown.wholePct,
        swallowedPct = shown.swallowedPct,
        stepSeconds = next(),
        stepsPerSecond = next(),
        rate = next(),
        reach = next(),
        speed = float(),
        playing = playing,
        fps = next(),
        gpuMs = next(),
        renderScale = next(),
        particles = int(),
        thermalStatus = int(),
        duty = next(),
        recordedMb = next(),
        branchedAtHours = next(),
        shockShare = ShockShare.entries[int()],
    )

    val runHours = next()
    val runEnergyDrift = next()
    val runMomentumDrift = next()
    val runPeak = next()
    val run = outcome()
    val runOutcome = OutcomeMetrics(
        diskMassLunar = run.diskMassLunar,
        diskIronPct = run.diskIronPct,
        escapingPct = run.escapingPct,
        peakTempK = runPeak,
        moonSeedMassLunar = run.moonSeedMassLunar,
        planetMass = run.planetMass,
        energyDriftPct = runEnergyDrift,
        angularMomentumDriftPct = runMomentumDrift,
        wholePct = run.wholePct,
        swallowedPct = run.swallowedPct,
    )

    val heard = next().toLong()
    val angle = float()
    val velocity = float()
    val massRatio = float()
    val coreFraction = float()
    val cooling = float()
    val seed = next().toLong()
    val particles = int()
    val custom = flag()
    val launch = CustomLaunch(float(), float(), float(), float(), float(), float())
    val params = ImpactParams(
        angle, velocity, massRatio, coreFraction, cooling, seed, particles, launch.takeIf { custom },
        earthSpin = float(), theiaSpin = float(), shockEngine = flag(), realRock = flag(), small = flag(),
        bodies = List(int()) { PlacedBody.of(int(), List(PlacedBody.NUMBERS - 1) { float() }) },
    )

    val autoParticles = int()
    val preview = ApproachPreview(
        hits = flag(),
        impactAngleDeg = float(),
        impactSpeedKms = float(),
        impactSpeedRatio = float(),
        missDistance = float(),
        impactParameter = float(),
        angularMomentum = float(),
        speedAtInfinityKms = float(),
        meeting = flag().let { any -> Meeting(flag(), next(), next(), next(), next()).takeIf { any } },
        topSpeedKms = float(),
    )
    val parts = List(int()) { Part(int(), int(), Way.entries[int()]) }
    val chosen = int()
    val taps = int()
    val trackedId = int()
    val camera = CameraSnap.entries[int()]

    val bodies = List(int()) {
        val id = int()
        val kind = BodyKind.entries[int()]
        Body(
            id = id,
            kind = kind,
            name = bodyName(kind, int(), params.small),
            massLunar = next(),
            distance = next(),
            semiMajorAxis = next(),
            periapsis = next(),
            eccentricity = next(),
            periodHours = next(),
            inclinationDeg = next(),
            ironPct = next(),
            meanTempK = next(),
        )
    }
    val bookmarks = List(int()) {
        Bookmark(hours = next(), kind = EventKind.entries[int()], strength = float(), impactorMassLunar = next())
    }
    val curve = List(int()) { float() }
    check(at == count) { "The engine sent $count values, $at were read" }
    return EngineState(
        telemetry, runHours, runOutcome, heard, params, autoParticles, preview, parts, chosen, taps, trackedId, camera, bodies, bookmarks, curve,
    )
}
