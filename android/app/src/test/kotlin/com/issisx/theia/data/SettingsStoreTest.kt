package com.issisx.theia.data

import androidx.datastore.preferences.core.emptyPreferences
import androidx.datastore.preferences.core.mutablePreferencesOf
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.core.stringSetPreferencesKey
import com.issisx.theia.model.CustomLaunch
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.Overlay
import com.issisx.theia.model.ViewMode
import org.junit.Assert.assertEquals
import org.junit.Test

class SettingsStoreTest {
    private val changed = AppSettings(
        viewMode = ViewMode.PHASE,
        overlays = setOf(Overlay.GRID, Overlay.ROCHE),
        haptics = false,
        softness = 0.35f,
        autoParticles = 65_536,
        lastParams = ImpactParams(
            angleDeg = 12f, velocity = 2.1f, massRatio = 0.4f, coreFraction = 0.2f, coolingBoost = 0f,
            seed = -9, particles = 8_192, custom = CustomLaunch(1f, 2f, 3f, 4f, 5f, 6f),
        ),
    )

    @Test fun `nothing stored gives the defaults`() {
        assertEquals(AppSettings(), emptyPreferences().toSettings("phone"))
    }

    @Test fun `settings survive storage unchanged`() {
        val stored = mutablePreferencesOf().apply { write(changed, "phone") }
        assertEquals(changed, stored.toSettings("phone"))
    }

    @Test fun `going back to a normal launch clears the slingshot`() {
        val stored = mutablePreferencesOf().apply { write(changed, "phone") }
        val plain = changed.copy(lastParams = changed.lastParams.copy(custom = null))
        stored.write(plain, "phone")
        assertEquals(plain, stored.toSettings("phone"))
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

    @Test fun `the measured particle count belongs to one phone`() {
        val stored = mutablePreferencesOf().apply { write(changed, "phone") }
        assertEquals(changed.copy(autoParticles = 0), stored.toSettings("other phone"))
    }
}
