package com.issisx.theia.data

import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.emptyPreferences
import androidx.datastore.preferences.core.mutablePreferencesOf
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.core.stringSetPreferencesKey
import com.issisx.theia.model.BodyType
import com.issisx.theia.model.CustomLaunch
import com.issisx.theia.model.GALAXIES
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.Kind
import com.issisx.theia.model.Overlay
import com.issisx.theia.model.PRESETS
import com.issisx.theia.model.PlacedBody
import com.issisx.theia.model.SCENES
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.Swing
import com.issisx.theia.model.ViewMode
import com.issisx.theia.model.usual
import com.issisx.theia.model.withCrash
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class SettingsStoreTest {
    private val changed = AppSettings(
        viewMode = ViewMode.PHASE,
        overlays = setOf(Overlay.GRID, Overlay.ROCHE),
        sound = false,
        haptics = false,
        pauseEvery = 0,
        softness = 0.35f,
        realPlanets = false,
        sunlight = false,
        liquidSkin = true,
        cutOpen = true,
        shockInside = false,
        debrisRain = false,
        vaporCloud = false,
        magmaOcean = false,
        fullSharpness = true,
        autoParticles = 65_536,
        lastParams = ImpactParams(
            angleDeg = 12f, velocity = 2.1f, massRatio = 0.4f, coreFraction = 0.2f, coolingBoost = 0f,
            seed = -9, particles = 20_000, custom = CustomLaunch(1f, 2f, 3f, 4f, 5f, 6f),
            earthSpin = 7.5f, theiaSpin = -3f, shockEngine = true, realRock = true, small = true,
        ),
        own = mapOf(
            Kind.PLANETS to ImpactParams(angleDeg = 5f, velocity = 1.82f, massRatio = 0.17f, coreFraction = 0.7f, particles = 150_000, theiaSpin = 9f),
            Kind.STARS to ImpactParams(seed = 12, bodies = listOf(PlacedBody(BodyType.HOLE, 4_300_000f), PlacedBody(BodyType.STAR, 0.7f, 200.5f, 1e-7f, -3f, -20f, 1f / 3, 0f, told = 20))),
            Kind.GALAXIES to ImpactParams(seed = 14, bodies = Swing(500f, 2000f, closest = 33f, speed = 0.8f).bodies()),
            Kind.SANDBOX to ImpactParams(seed = 13, bodies = List(8) { PlacedBody(BodyType.PLANET, 0.1f * it, x = 9f * it) }),
        ),
        sandbox = true,
    )

    @Test fun `nothing stored gives the defaults`() {
        assertEquals(AppSettings(), emptyPreferences().toSettings("phone"))
    }

    @Test fun `settings survive storage unchanged`() {
        val stored = mutablePreferencesOf().apply { write(changed, "phone") }
        assertEquals(changed, stored.toSettings("phone"))
    }

    @Test fun `a scene is what comes up again, and going back to planets clears it`() {
        val stored = mutablePreferencesOf().apply { write(changed, "phone") }
        for (last in (SCENES + GALAXIES).map { it.params } + ImpactParams()) {
            val now = changed.copy(lastParams = last)
            stored.write(now, "phone")
            assertEquals(now, stored.toSettings("phone"))
        }
    }

    @Test fun `a scene that cannot be read is none`() {
        val stored = mutablePreferencesOf().apply { write(changed.copy(lastParams = SCENES[0].params), "phone") }
        for (key in listOf("bodies", "scene_bodies", "galaxies_bodies", "sandbox_bodies")) stored[stringPreferencesKey(key)] = "COMET 1 2 3"
        assertEquals(ImpactParams(), stored.toSettings("phone").lastParams)
        assertEquals("the planets are still there", setOf(Kind.PLANETS), stored.toSettings("phone").own.keys)
    }

    @Test fun `going back to a normal launch clears the slingshot`() {
        val stored = mutablePreferencesOf().apply { write(changed, "phone") }
        val plain = changed.copy(lastParams = changed.lastParams.copy(custom = null))
        stored.write(plain, "phone")
        assertEquals(plain, stored.toSettings("phone"))
    }

    @Test fun `the kind of rock set by hand outlasts a crash that needs real rock, and a restart`() {
        val (needy, others) = PRESETS.partition { it.needsRealRock }
        for (byHand in listOf(false, true)) {
            val state = SimUiState().withCrash(ImpactParams(realRock = byHand)).let { it.withCrash(needy.single().like(it.usual)) }
            assertEquals(true, state.params.realRock)
            val stored = mutablePreferencesOf().apply { write(AppSettings(lastParams = state.params, own = state.own, ownRock = state.ownRock), "phone") }
            val saved = stored.toSettings("phone")
            val again = SimUiState(own = saved.own, ownRock = saved.ownRock).withCrash(saved.lastParams)
            assertEquals(state, again)
            for (next in others) assertEquals(byHand, again.withCrash(next.like(again.usual)).params.realRock)
        }
    }

    @Test fun `an older version had no such crash, so its last one tells the kind of rock`() {
        for (byHand in listOf(false, true)) {
            val stored = mutablePreferencesOf().apply { write(AppSettings(lastParams = ImpactParams(realRock = byHand)), "phone") }
            stored.remove(booleanPreferencesKey("real_rock_by_hand"))
            assertEquals(byHand, stored.toSettings("phone").ownRock)
        }
    }

    @Test fun `all overlays off stays off`() {
        val none = AppSettings(overlays = emptySet())
        val stored = mutablePreferencesOf().apply { write(none, "phone") }
        assertEquals(none, stored.toSettings("phone"))
    }

    @Test fun `unknown names fall back`() {
        val stored = mutablePreferencesOf(
            stringPreferencesKey("view_mode") to "XRAY",
            stringSetPreferencesKey("overlays") to setOf("AURORA"),
        )
        assertEquals(AppSettings(), stored.toSettings("phone"))
        stored[stringSetPreferencesKey("overlays")] = setOf("AURORA", "GRID")
        assertEquals(setOf(Overlay.GRID), stored.toSettings("phone").overlays)
    }

    @Test fun `a particle count of an older version becomes the nearest one on offer`() {
        for ((old, new) in listOf(262_144 to 250_000, 131_072 to 150_000, 65_536 to 50_000, 8_192 to 10_000, 0 to 0)) {
            val stored = mutablePreferencesOf().apply { write(AppSettings(lastParams = ImpactParams(particles = old)), "phone") }
            assertEquals(new, stored.toSettings("phone").lastParams.particles)
        }
    }

    @Test fun `a pause that is not on offer falls back`() {
        val stored = mutablePreferencesOf().apply { write(AppSettings(pauseEvery = 7), "phone") }
        assertEquals(AppSettings(), stored.toSettings("phone"))
    }

    @Test fun `the measured particle count belongs to one phone`() {
        val stored = mutablePreferencesOf().apply { write(changed, "phone") }
        assertEquals(changed.copy(autoParticles = 0), stored.toSettings("other phone"))
    }
}
