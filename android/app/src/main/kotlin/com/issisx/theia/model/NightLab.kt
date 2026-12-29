package com.issisx.theia.model

/**
 * The night lab runs crash after crash by itself and draws a map from them: which angle and speed leave a disk that
 * can become a moon. Everything else about the planets comes from the settings, so each set of them has its own map.
 */
object NightLab {
    val ANGLES = listOf(10f, 20f, 30f, 40f, 50f, 60f, 70f, 80f)
    /** Closer together at the slow end: that is where a little decides between a moon and a near miss. */
    val SPEEDS = listOf(1f, 1.05f, 1.1f, 1.2f, 1.4f, 1.7f, 2f)

    /** Enough to tell a moon-making crash from the others, and dozens of them fit into a night. */
    const val PARTICLES = 20_000
    /** Of the GPU time that a run on its own would take. */
    const val GPU_SHARE = 0.7
    /** The phone's battery is never run down further, in percent. */
    const val RESERVE = 15

    /** Simulated hours: a crash is judged after the first, at the latest after the last. */
    const val ENOUGH = 12.0
    const val LAST = 23.5
    /** So long after a big piece has fallen back, what is left has found its orbits. */
    private const val CALM = 6.0

    val cells: List<LabCell> = SPEEDS.indices.flatMap { row -> ANGLES.indices.map { LabCell(it, row) } }

    /** Coarse first, so that a map cut short still covers everything. */
    private val order = cells.sortedBy { (it.column % 2) + 2 * (it.row % 2) }

    /** What START runs: the marked cells, else all that have no result yet, else all of them once more. */
    fun plan(marked: Set<LabCell>, done: Map<LabCell, LabResult>): List<LabCell> =
        order.filter { it in marked }.ifEmpty { order.filter { it !in done } }.ifEmpty { order }

    /** Always with the same engine, so that one map holds all crashes of a world, and always of Earth and Theia. */
    fun params(world: ImpactParams, cell: LabCell, round: Int) = world.copy(
        angleDeg = cell.angleDeg, velocity = cell.velocity, custom = null, particles = PARTICLES, seed = world.seed + round,
        shockEngine = false, small = false, bodies = emptyList(),
    )

    /** The results for planets like those of [world], by cell. */
    fun map(crashes: List<LabCrash>, world: ImpactParams): Map<LabCell, LabResult> = crashes
        .filter { sameWorld(it.params, world) }
        .groupBy { c -> LabCell(ANGLES.indexOf(c.params.angleDeg), SPEEDS.indexOf(c.params.velocity)) }
        .filterKeys { it.column >= 0 && it.row >= 0 }
        .mapValues { (_, all) ->
            fun mean(value: (OutcomeMetrics) -> Double) = all.sumOf { value(it.outcome) } / all.size
            LabResult(
                crashes = all.size,
                diskMassLunar = mean { it.diskMassLunar },
                moonSeedMassLunar = mean { it.moonSeedMassLunar },
                diskIronPct = mean { it.diskIronPct },
                escapingPct = mean { it.escapingPct },
                fate = all.groupingBy { it.fate }.eachCount().maxBy { it.value }.key,
            )
        }

    fun sameWorld(a: ImpactParams, b: ImpactParams) = a.massRatio == b.massRatio && a.coreFraction == b.coreFraction &&
        a.coolingBoost == b.coolingBoost && a.earthSpin == b.earthSpin && a.theiaSpin == b.theiaSpin && a.realRock == b.realRock

    /** What has become of Theia, from the bodies there are after the crash. */
    fun fate(bodies: List<Body>, params: ImpactParams): Fate {
        val theia = params.massRatio * params.bothLunar
        val rest = bodies.filter { it.kind != BodyKind.EARTH }.maxByOrNull { it.massLunar }
        return when {
            rest == null || rest.massLunar < theia / 2 -> Fate.BROKEN
            rest.kind == BodyKind.ESCAPING || !rest.periodHours.isFinite() -> Fate.GONE
            rest.periapsis < GRAZING -> Fate.COMING_BACK
            else -> Fate.BROKEN  // a whole moon, and counted as one
        }
    }

    /** An orbit that comes as close as this to Earth's center, in Earth radii, ends in Earth. */
    private const val GRAZING = 2.0

    /** Whether a crash has shown what comes of it. */
    fun judged(hours: Double, fate: Fate, events: List<Bookmark>): Boolean {
        if (hours < ENOUGH) return false
        val lastBig = events.filter { it.impactorMassLunar >= 1 }.maxOfOrNull { it.hours } ?: 0.0
        return hours >= LAST || fate != Fate.COMING_BACK && hours >= lastBig + CALM
    }
}

/** One square of the map: which of the angles, which of the speeds. */
data class LabCell(val column: Int, val row: Int) {
    val angleDeg get() = NightLab.ANGLES[column]
    val velocity get() = NightLab.SPEEDS[row]
}

/** What became of Theia. The order is stored. */
enum class Fate { BROKEN, GONE, COMING_BACK }

/** One crash of the night lab. */
data class LabCrash(
    val params: ImpactParams,
    val hours: Double,
    /** How long the phone took. */
    val seconds: Double,
    val outcome: OutcomeMetrics,
    val fate: Fate,
)

/** What the crashes of one cell came to, on average. */
data class LabResult(
    val crashes: Int,
    val diskMassLunar: Double,
    val moonSeedMassLunar: Double,
    val diskIronPct: Double,
    val escapingPct: Double,
    val fate: Fate,
)

data class Power(val plugged: Boolean, val percent: Int) {
    /** What is left is for the phone, not for a run that nobody watches. */
    val short: Boolean get() = !plugged && percent < NightLab.RESERVE
}

/** Why the lab stands still. */
enum class LabWait { CHARGER, BATTERY }

data class LabState(
    val crashes: List<LabCrash> = emptyList(),
    /** What START shall run, nothing for the whole map. A cell loses its mark with its result. */
    val marked: Set<LabCell> = emptySet(),
    /** How many crashes are still to come, with the one under way. */
    val left: Int = 0,
    /** Null until Android has told. */
    val power: Power? = null,
    /** The crash under way; null while the lab is off. */
    val running: LabCell? = null,
    val waiting: LabWait? = null,
)

/** What keeps the lab from running now. [withoutCharger] is what the user has agreed to. */
fun Power.holdsBack(withoutCharger: Boolean): LabWait? = when {
    percent < NightLab.RESERVE -> LabWait.BATTERY
    !plugged && !withoutCharger -> LabWait.CHARGER
    else -> null
}
