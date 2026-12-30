package com.issisx.theia.data

import android.content.Context
import android.os.Build
import androidx.datastore.core.handlers.ReplaceFileCorruptionHandler
import androidx.datastore.preferences.core.MutablePreferences
import androidx.datastore.preferences.core.Preferences
import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.emptyPreferences
import androidx.datastore.preferences.core.floatPreferencesKey
import androidx.datastore.preferences.core.intPreferencesKey
import androidx.datastore.preferences.core.longPreferencesKey
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.core.stringSetPreferencesKey
import androidx.datastore.preferences.preferencesDataStore
import com.issisx.theia.model.CustomLaunch
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.Kind
import com.issisx.theia.model.Overlay
import com.issisx.theia.model.PlacedBody
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.ViewMode
import java.io.IOException
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.catch
import kotlinx.coroutines.flow.map

data class AppSettings(
    val viewMode: ViewMode = ViewMode.THERMAL,
    val overlays: Set<Overlay> = setOf(Overlay.LABELS, Overlay.TRAILS, Overlay.SHOCKS),
    val softness: Float = SimUiState.DEFAULT_SOFTNESS,
    val gasSoftness: Float = SimUiState.DEFAULT_SOFTNESS,
    val realPlanets: Boolean = true,
    val sunlight: Boolean = true,
    val liquidSkin: Boolean = false,
    val cutOpen: Boolean = false,
    val shockInside: Boolean = true,
    val debrisRain: Boolean = true,
    val vaporCloud: Boolean = true,
    val magmaOcean: Boolean = true,
    val fullSharpness: Boolean = false,
    val sound: Boolean = true,
    val haptics: Boolean = true,
    val pauseEvery: Int = SimUiState.DEFAULT_PAUSE,
    /** Particle count measured for this device; 0 = not measured yet. */
    val autoParticles: Int = 0,
    val lastParams: ImpactParams = ImpactParams(),
    /** The last settings of each kind that were none of the ready-made ones. */
    val own: Map<Kind, ImpactParams> = emptyMap(),
    /** The last scene was open in the sandbox. */
    val sandbox: Boolean = false,
    /** The box "Real rock" as set by hand, see [SimUiState.ownRock]. */
    val ownRock: Boolean = false,
)

private val Context.settingsData by preferencesDataStore(
    name = "settings",
    corruptionHandler = ReplaceFileCorruptionHandler { emptyPreferences() },
)

class SettingsStore(context: Context) {
    private val data = context.applicationContext.settingsData
    private val here = context.run { "${Build.MODEL} ${packageManager.getPackageInfo(packageName, 0).lastUpdateTime}" }

    val settings: Flow<AppSettings> = data.data
        .catch { if (it is IOException) emit(emptyPreferences()) else throw it }
        .map { it.toSettings(here) }

    suspend fun update(transform: (AppSettings) -> AppSettings) {
        data.edit { it.write(transform(it.toSettings(here)), here) }
    }
}

private object Keys {
    val viewMode = stringPreferencesKey("view_mode")
    val overlays = stringSetPreferencesKey("overlays")
    val softness = floatPreferencesKey("softness")
    val gasSoftness = floatPreferencesKey("gas_softness")
    val realPlanets = booleanPreferencesKey("real_planets")
    val sunlight = booleanPreferencesKey("sunlight")
    val liquidSkin = booleanPreferencesKey("liquid_skin")
    val cutOpen = booleanPreferencesKey("cut_open")
    val shockInside = booleanPreferencesKey("shock_inside")
    val debrisRain = booleanPreferencesKey("debris_rain")
    val vaporCloud = booleanPreferencesKey("vapor_cloud")
    val magmaOcean = booleanPreferencesKey("magma_ocean")
    val fullSharpness = booleanPreferencesKey("full_sharpness")
    val sound = booleanPreferencesKey("sound")
    val haptics = booleanPreferencesKey("haptics")
    val pauseEvery = intPreferencesKey("pause_every")
    val ownRock = booleanPreferencesKey("real_rock_by_hand")
    val sandbox = booleanPreferencesKey("sandbox")
    val autoParticles = intPreferencesKey("auto_particles")
    val autoParticlesMeasured = stringPreferencesKey("auto_particles_device")
}

/** Where the settings of a crash are kept. */
private class ParamKeys(prefix: String) {
    val angle = floatPreferencesKey("${prefix}angle_deg")
    val velocity = floatPreferencesKey("${prefix}velocity")
    val massRatio = floatPreferencesKey("${prefix}mass_ratio")
    val coreFraction = floatPreferencesKey("${prefix}core_fraction")
    val cooling = floatPreferencesKey("${prefix}cooling_boost")
    val seed = longPreferencesKey("${prefix}seed")
    val particles = intPreferencesKey("${prefix}particles")
    val earthSpin = floatPreferencesKey("${prefix}earth_spin")
    val theiaSpin = floatPreferencesKey("${prefix}theia_spin")
    val shockEngine = booleanPreferencesKey("${prefix}shock_engine")
    val realRock = booleanPreferencesKey("${prefix}real_rock")
    val small = booleanPreferencesKey("${prefix}small_worlds")
    val bodies = stringPreferencesKey("${prefix}bodies")
    val custom = listOf("x", "y", "z", "vx", "vy", "vz").map { floatPreferencesKey("${prefix}custom_$it") }
}

private val last = ParamKeys("")
private val own = mapOf(Kind.PLANETS to ParamKeys("own_"), Kind.STARS to ParamKeys("scene_"), Kind.SANDBOX to ParamKeys("sandbox_"))

/**
 * `here` names this phone and this installation of the app. The measured particle count is only good
 * where it was measured: not on another phone that restored a backup, and not for a new version, whose
 * physics may be faster.
 */
internal fun Preferences.toSettings(here: String): AppSettings {
    val fallback = AppSettings()
    return AppSettings(
        viewMode = ViewMode.entries.find { it.name == this[Keys.viewMode] } ?: fallback.viewMode,
        overlays = this[Keys.overlays]?.let(::overlaysNamed) ?: fallback.overlays,
        softness = this[Keys.softness]?.coerceIn(0f, 1f) ?: fallback.softness,
        gasSoftness = this[Keys.gasSoftness]?.coerceIn(0f, 1f) ?: fallback.gasSoftness,
        realPlanets = this[Keys.realPlanets] ?: fallback.realPlanets,
        sunlight = this[Keys.sunlight] ?: fallback.sunlight,
        liquidSkin = this[Keys.liquidSkin] ?: fallback.liquidSkin,
        cutOpen = this[Keys.cutOpen] ?: fallback.cutOpen,
        shockInside = this[Keys.shockInside] ?: fallback.shockInside,
        debrisRain = this[Keys.debrisRain] ?: fallback.debrisRain,
        vaporCloud = this[Keys.vaporCloud] ?: fallback.vaporCloud,
        magmaOcean = this[Keys.magmaOcean] ?: fallback.magmaOcean,
        fullSharpness = this[Keys.fullSharpness] ?: fallback.fullSharpness,
        sound = this[Keys.sound] ?: fallback.sound,
        haptics = this[Keys.haptics] ?: fallback.haptics,
        pauseEvery = this[Keys.pauseEvery]?.takeIf { it in SimUiState.PAUSE_CHOICES } ?: fallback.pauseEvery,
        autoParticles = this[Keys.autoParticles]?.takeIf { this[Keys.autoParticlesMeasured] == here }
            ?: fallback.autoParticles,
        lastParams = params(last),
        own = own.filterValues { it.angle in this }.mapValues { params(it.value) }.filter { (kind, it) -> it.scene == (kind != Kind.PLANETS) },
        sandbox = this[Keys.sandbox] ?: fallback.sandbox,
        ownRock = this[Keys.ownRock] ?: params(last).realRock,  // older versions had no crash that ticks the box by itself
    )
}

private fun Preferences.params(keys: ParamKeys): ImpactParams {
    val fallback = ImpactParams()
    val launch = keys.custom.mapNotNull { this[it] }
    return ImpactParams(
        angleDeg = this[keys.angle] ?: fallback.angleDeg,
        velocity = this[keys.velocity] ?: fallback.velocity,
        massRatio = this[keys.massRatio] ?: fallback.massRatio,
        coreFraction = this[keys.coreFraction] ?: fallback.coreFraction,
        coolingBoost = this[keys.cooling] ?: fallback.coolingBoost,
        seed = this[keys.seed] ?: fallback.seed,
        particles = ImpactParams.nearestChoice(this[keys.particles] ?: fallback.particles),
        custom = if (launch.size == keys.custom.size) {
            CustomLaunch(launch[0], launch[1], launch[2], launch[3], launch[4], launch[5])
        } else {
            null
        },
        earthSpin = this[keys.earthSpin] ?: fallback.earthSpin,
        theiaSpin = this[keys.theiaSpin] ?: fallback.theiaSpin,
        shockEngine = this[keys.shockEngine] ?: fallback.shockEngine,
        realRock = this[keys.realRock] ?: fallback.realRock,
        small = this[keys.small] ?: fallback.small,
        bodies = PlacedBody.read(this[keys.bodies].orEmpty()),
    )
}

internal fun MutablePreferences.write(settings: AppSettings, here: String) {
    this[Keys.viewMode] = settings.viewMode.name
    this[Keys.overlays] = settings.overlays.mapTo(mutableSetOf()) { it.name }
    this[Keys.softness] = settings.softness
    this[Keys.gasSoftness] = settings.gasSoftness
    this[Keys.realPlanets] = settings.realPlanets
    this[Keys.sunlight] = settings.sunlight
    this[Keys.liquidSkin] = settings.liquidSkin
    this[Keys.cutOpen] = settings.cutOpen
    this[Keys.shockInside] = settings.shockInside
    this[Keys.debrisRain] = settings.debrisRain
    this[Keys.vaporCloud] = settings.vaporCloud
    this[Keys.magmaOcean] = settings.magmaOcean
    this[Keys.fullSharpness] = settings.fullSharpness
    this[Keys.sound] = settings.sound
    this[Keys.haptics] = settings.haptics
    this[Keys.pauseEvery] = settings.pauseEvery
    this[Keys.autoParticles] = settings.autoParticles
    this[Keys.autoParticlesMeasured] = here
    write(settings.lastParams, last)
    for ((kind, params) in settings.own) write(params, own.getValue(kind))
    this[Keys.sandbox] = settings.sandbox
    this[Keys.ownRock] = settings.ownRock
}

private fun MutablePreferences.write(params: ImpactParams, keys: ParamKeys) {
    this[keys.angle] = params.angleDeg
    this[keys.velocity] = params.velocity
    this[keys.massRatio] = params.massRatio
    this[keys.coreFraction] = params.coreFraction
    this[keys.cooling] = params.coolingBoost
    this[keys.seed] = params.seed
    this[keys.particles] = params.particles
    this[keys.earthSpin] = params.earthSpin
    this[keys.theiaSpin] = params.theiaSpin
    this[keys.shockEngine] = params.shockEngine
    this[keys.realRock] = params.realRock
    this[keys.small] = params.small
    this[keys.bodies] = PlacedBody.write(params.bodies)
    val launch = params.custom?.run { listOf(x, y, z, vx, vy, vz) }
    keys.custom.forEachIndexed { i, key -> if (launch != null) this[key] = launch[i] else remove(key) }
}

/** Null when names were stored but none is known any more; an empty set is a valid choice. */
private fun overlaysNamed(names: Set<String>): Set<Overlay>? {
    val known = Overlay.entries.filterTo(mutableSetOf()) { it.name in names }
    return known.takeIf { it.isNotEmpty() || names.isEmpty() }
}
