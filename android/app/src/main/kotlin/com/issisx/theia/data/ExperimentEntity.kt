package com.issisx.theia.data

import androidx.room.ColumnInfo
import androidx.room.Embedded
import androidx.room.Entity
import androidx.room.PrimaryKey
import com.issisx.theia.model.CustomLaunch
import com.issisx.theia.model.Experiment
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.OutcomeMetrics
import com.issisx.theia.model.PlacedBody
import com.issisx.theia.model.ShockShare

/** One saved run as stored on disk. Changing a column needs a new database version and a migration. */
@Entity(tableName = "experiments")
data class ExperimentEntity(
    @PrimaryKey(autoGenerate = true) val id: Long,
    val name: String,
    val savedAtMillis: Long,
    @Embedded(prefix = "param_") val params: ParamColumns,
    /** All null unless the run was launched with the slingshot. */
    @Embedded(prefix = "custom_") val custom: LaunchColumns?,
    val particles: Int,
    val hours: Double,
    val branchedAtHours: Double?,
    /** One of [ShockShare]. Since version 4. Before it, there was only the usual engine. */
    @ColumnInfo(defaultValue = "0") val shockShare: Int,
    /** Since version 5. Before it, there were only the simple formulas. */
    @ColumnInfo(defaultValue = "0") val realRock: Boolean,
    @Embedded(prefix = "out_") val outcome: OutcomeColumns,
)

data class ParamColumns(
    val angleDeg: Float,
    val velocity: Float,
    val massRatio: Float,
    val coreFraction: Float,
    val coolingBoost: Float,
    val seed: Long,
    val particles: Int,
    // Since version 2. Before it, no planet turned.
    @ColumnInfo(defaultValue = "0") val earthSpin: Float,
    @ColumnInfo(defaultValue = "0") val theiaSpin: Float,
    /** Since version 6. Before it, all were as big as Earth and Theia. */
    @ColumnInfo(defaultValue = "0") val small: Boolean,
    /** Since version 7: what stands in the scene, as [PlacedBody.write] puts it. Empty for two planets. */
    @ColumnInfo(defaultValue = "") val bodies: String,
)

data class LaunchColumns(
    val x: Float, val y: Float, val z: Float,
    val vx: Float, val vy: Float, val vz: Float,
)

data class OutcomeColumns(
    val diskMassLunar: Double,
    val diskIronPct: Double,
    val escapingPct: Double,
    val peakTempK: Double,
    val moonSeedMassLunar: Double,
    val planetMass: Double,
    val energyDriftPct: Double,
    val angularMomentumDriftPct: Double,
    // Since version 7. They only mean something in a scene.
    @ColumnInfo(defaultValue = "0") val wholePct: Double,
    @ColumnInfo(defaultValue = "0") val swallowedPct: Double,
)

internal fun Experiment.toEntity() = ExperimentEntity(
    id = id,
    name = name,
    savedAtMillis = savedAtMillis,
    params = params.toColumns(),
    custom = params.custom?.run { LaunchColumns(x, y, z, vx, vy, vz) },
    particles = particles,
    hours = hours,
    branchedAtHours = branchedAtHours,
    shockShare = shockShare.ordinal,
    realRock = params.realRock,
    outcome = outcome.toColumns(),
)

internal fun ExperimentEntity.toModel(fileBytes: Long = 0) = Experiment(
    id = id,
    name = name,
    savedAtMillis = savedAtMillis,
    params = params.toModel(custom?.run { CustomLaunch(x, y, z, vx, vy, vz) }, shockEngine = shockShare != ShockShare.NONE.ordinal, realRock = realRock),
    particles = particles,
    hours = hours,
    branchedAtHours = branchedAtHours,
    outcome = outcome.toModel(),
    shockShare = ShockShare.entries[shockShare],
    fileBytes = fileBytes,
)

internal fun ImpactParams.toColumns() =
    ParamColumns(angleDeg, velocity, massRatio, coreFraction, coolingBoost, seed, particles, earthSpin, theiaSpin, small, PlacedBody.write(bodies))

internal fun ParamColumns.toModel(custom: CustomLaunch? = null, shockEngine: Boolean = false, realRock: Boolean = false) = ImpactParams(
    angleDeg = angleDeg,
    velocity = velocity,
    massRatio = massRatio,
    coreFraction = coreFraction,
    coolingBoost = coolingBoost,
    seed = seed,
    particles = particles,
    custom = custom,
    earthSpin = earthSpin,
    theiaSpin = theiaSpin,
    shockEngine = shockEngine,
    realRock = realRock,
    small = small,
    bodies = PlacedBody.read(bodies),
)

internal fun OutcomeMetrics.toColumns() = OutcomeColumns(
    diskMassLunar = diskMassLunar.orZero(),
    diskIronPct = diskIronPct.orZero(),
    escapingPct = escapingPct.orZero(),
    peakTempK = peakTempK.orZero(),
    moonSeedMassLunar = moonSeedMassLunar.orZero(),
    planetMass = planetMass.orZero(),
    energyDriftPct = energyDriftPct.orZero(),
    angularMomentumDriftPct = angularMomentumDriftPct.orZero(),
    wholePct = wholePct.orZero(),
    swallowedPct = swallowedPct.orZero(),
)

internal fun OutcomeColumns.toModel() = OutcomeMetrics(
    diskMassLunar = diskMassLunar,
    diskIronPct = diskIronPct,
    escapingPct = escapingPct,
    peakTempK = peakTempK,
    moonSeedMassLunar = moonSeedMassLunar,
    planetMass = planetMass,
    energyDriftPct = energyDriftPct,
    angularMomentumDriftPct = angularMomentumDriftPct,
    wholePct = wholePct,
    swallowedPct = swallowedPct,
)

/** SQLite stores NaN as NULL, which a required column rejects: the save would fail. */
private fun Double.orZero() = if (isNaN()) 0.0 else this
