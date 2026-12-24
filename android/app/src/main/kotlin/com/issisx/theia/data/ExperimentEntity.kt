package com.issisx.theia.data

import androidx.room.ColumnInfo
import androidx.room.Embedded
import androidx.room.Entity
import androidx.room.PrimaryKey
import com.issisx.theia.model.CustomLaunch
import com.issisx.theia.model.Experiment
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.OutcomeMetrics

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
)

internal fun Experiment.toEntity() = ExperimentEntity(
    id = id,
    name = name,
    savedAtMillis = savedAtMillis,
    params = ParamColumns(
        angleDeg = params.angleDeg,
        velocity = params.velocity,
        massRatio = params.massRatio,
        coreFraction = params.coreFraction,
        coolingBoost = params.coolingBoost,
        seed = params.seed,
        particles = params.particles,
        earthSpin = params.earthSpin,
        theiaSpin = params.theiaSpin,
    ),
    custom = params.custom?.run { LaunchColumns(x, y, z, vx, vy, vz) },
    particles = particles,
    hours = hours,
    branchedAtHours = branchedAtHours,
    outcome = OutcomeColumns(
        diskMassLunar = outcome.diskMassLunar.orZero(),
        diskIronPct = outcome.diskIronPct.orZero(),
        escapingPct = outcome.escapingPct.orZero(),
        peakTempK = outcome.peakTempK.orZero(),
        moonSeedMassLunar = outcome.moonSeedMassLunar.orZero(),
        planetMass = outcome.planetMass.orZero(),
        energyDriftPct = outcome.energyDriftPct.orZero(),
        angularMomentumDriftPct = outcome.angularMomentumDriftPct.orZero(),
    ),
)

internal fun ExperimentEntity.toModel(fileBytes: Long = 0) = Experiment(
    id = id,
    name = name,
    savedAtMillis = savedAtMillis,
    params = ImpactParams(
        angleDeg = params.angleDeg,
        velocity = params.velocity,
        massRatio = params.massRatio,
        coreFraction = params.coreFraction,
        coolingBoost = params.coolingBoost,
        seed = params.seed,
        particles = params.particles,
        custom = custom?.run { CustomLaunch(x, y, z, vx, vy, vz) },
        earthSpin = params.earthSpin,
        theiaSpin = params.theiaSpin,
    ),
    particles = particles,
    hours = hours,
    branchedAtHours = branchedAtHours,
    outcome = outcome.run {
        OutcomeMetrics(
            diskMassLunar = diskMassLunar,
            diskIronPct = diskIronPct,
            escapingPct = escapingPct,
            peakTempK = peakTempK,
            moonSeedMassLunar = moonSeedMassLunar,
            planetMass = planetMass,
            energyDriftPct = energyDriftPct,
            angularMomentumDriftPct = angularMomentumDriftPct,
        )
    },
    fileBytes = fileBytes,
)

/** SQLite stores NaN as NULL, which a required column rejects: the save would fail. */
private fun Double.orZero() = if (isNaN()) 0.0 else this
