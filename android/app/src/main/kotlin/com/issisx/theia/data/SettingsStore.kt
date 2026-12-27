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
import com.issisx.theia.model.Overlay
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
    val liquidSkin: Boolean = false,
    val cutOpen: Boolean = false,
    val shockInside: Boolean = true,
    val sound: Boolean = true,
    val haptics: Boolean = true,
    /** Particle count measured for this device; 0 = not measured yet. */
    val autoParticles: Int = 0,
    val lastParams: ImpactParams = ImpactParams(),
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
    val liquidSkin = booleanPreferencesKey("liquid_skin")
    val cutOpen = booleanPreferencesKey("cut_open")
    val shockInside = booleanPreferencesKey("shock_inside")
    val sound = booleanPreferencesKey("sound")
    val haptics = booleanPreferencesKey("haptics")
    val autoParticles = intPreferencesKey("auto_particles")
    val autoParticlesMeasured = stringPreferencesKey("auto_particles_device")
    val angle = floatPreferencesKey("angle_deg")
    val velocity = floatPreferencesKey("velocity")
    val massRatio = floatPreferencesKey("mass_ratio")
    val coreFraction = floatPreferencesKey("core_fraction")
    val cooling = floatPreferencesKey("cooling_boost")
    val seed = longPreferencesKey("seed")
    val particles = intPreferencesKey("particles")
    val earthSpin = floatPreferencesKey("earth_spin")
    val theiaSpin = floatPreferencesKey("theia_spin")
    val custom = listOf("x", "y", "z", "vx", "vy", "vz").map { floatPreferencesKey("custom_$it") }
}

/**
 * `here` names this phone and this installation of the app. The measured particle count is only good
 * where it was measured: not on another phone that restored a backup, and not for a new version, whose
 * physics may be faster.
 */
internal fun Preferences.toSettings(here: String): AppSettings {
    val fallback = AppSettings()
    val params = fallback.lastParams
    val launch = Keys.custom.mapNotNull { this[it] }
    return AppSettings(
        viewMode = ViewMode.entries.find { it.name == this[Keys.viewMode] } ?: fallback.viewMode,
        overlays = this[Keys.overlays]?.let(::overlaysNamed) ?: fallback.overlays,
        softness = this[Keys.softness]?.coerceIn(0f, 1f) ?: fallback.softness,
        liquidSkin = this[Keys.liquidSkin] ?: fallback.liquidSkin,
        cutOpen = this[Keys.cutOpen] ?: fallback.cutOpen,
        shockInside = this[Keys.shockInside] ?: fallback.shockInside,
        sound = this[Keys.sound] ?: fallback.sound,
        haptics = this[Keys.haptics] ?: fallback.haptics,
        autoParticles = this[Keys.autoParticles]?.takeIf { this[Keys.autoParticlesMeasured] == here }
            ?: fallback.autoParticles,
        lastParams = ImpactParams(
            angleDeg = this[Keys.angle] ?: params.angleDeg,
            velocity = this[Keys.velocity] ?: params.velocity,
            massRatio = this[Keys.massRatio] ?: params.massRatio,
            coreFraction = this[Keys.coreFraction] ?: params.coreFraction,
            coolingBoost = this[Keys.cooling] ?: params.coolingBoost,
            seed = this[Keys.seed] ?: params.seed,
            particles = ImpactParams.nearestChoice(this[Keys.particles] ?: params.particles),
            custom = if (launch.size == Keys.custom.size) {
                CustomLaunch(launch[0], launch[1], launch[2], launch[3], launch[4], launch[5])
            } else {
                null
            },
            earthSpin = this[Keys.earthSpin] ?: params.earthSpin,
            theiaSpin = this[Keys.theiaSpin] ?: params.theiaSpin,
        ),
    )
}

internal fun MutablePreferences.write(settings: AppSettings, here: String) {
    this[Keys.viewMode] = settings.viewMode.name
    this[Keys.overlays] = settings.overlays.mapTo(mutableSetOf()) { it.name }
    this[Keys.softness] = settings.softness
    this[Keys.liquidSkin] = settings.liquidSkin
    this[Keys.cutOpen] = settings.cutOpen
    this[Keys.shockInside] = settings.shockInside
    this[Keys.sound] = settings.sound
    this[Keys.haptics] = settings.haptics
    this[Keys.autoParticles] = settings.autoParticles
    this[Keys.autoParticlesMeasured] = here
    val params = settings.lastParams
    this[Keys.angle] = params.angleDeg
    this[Keys.velocity] = params.velocity
    this[Keys.massRatio] = params.massRatio
    this[Keys.coreFraction] = params.coreFraction
    this[Keys.cooling] = params.coolingBoost
    this[Keys.seed] = params.seed
    this[Keys.particles] = params.particles
    this[Keys.earthSpin] = params.earthSpin
    this[Keys.theiaSpin] = params.theiaSpin
    val launch = params.custom?.run { listOf(x, y, z, vx, vy, vz) }
    Keys.custom.forEachIndexed { i, key -> if (launch != null) this[key] = launch[i] else remove(key) }
}

/** Null when names were stored but none is known any more; an empty set is a valid choice. */
private fun overlaysNamed(names: Set<String>): Set<Overlay>? {
    val known = Overlay.entries.filterTo(mutableSetOf()) { it.name in names }
    return known.takeIf { it.isNotEmpty() || names.isEmpty() }
}
