package com.issisx.theia.engine

import com.issisx.theia.model.BodyKind
import com.issisx.theia.model.CameraSnap
import com.issisx.theia.model.EventKind
import com.issisx.theia.model.Overlay
import com.issisx.theia.model.RunMode
import com.issisx.theia.model.ShockShare
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Test

class EngineStateTest {
    private val shown = listOf(0.98, 1.09, 2.91, 1.5, 4.0, 0.25, 1.01, 21_000.0)
    private val whole = listOf(0.97, 1.08, 2.90, 1.6, 5.0, 0.30, 1.02, 19_000.0)

    private fun state(custom: Boolean = false, camera: Int = 0, small: Boolean = false) = buildList<Double> {
        addAll(listOf(3.0, 1.5, 12.0, 1.0, 0.0, 1.0, -0.02, 0.11, 1.2, 14.5, 3.0, 40.0))
        addAll(shown)
        addAll(listOf(9.5, 30.0, 0.2, 1.4, -2.0, 60.0, 11.0, 0.55, 32_768.0, 2.0, 0.6, 210.0, -1.0, 2.0))
        addAll(listOf(12.5, 0.03, 0.12, 24_000.0))
        addAll(whole)
        addAll(listOf(45.0, 1.05, 0.13, 0.30, 500.0, 999_999_999_999.0, 0.0, if (custom) 1.0 else 0.0, 3.0, 2.0, 0.0, -0.5, 0.0, 0.0, 8.5, -2.0, 0.0, 1.0))
        add(if (small) 1.0 else 0.0)
        addAll(listOf(65_536.0, 1.0, 45.0, 9.5, 1.05, 0.0, 0.71, 1.18, 2.4, 4.0, camera.toDouble()))
        add(2.0)
        addAll(listOf(1.0, 0.0, 1.0, 80.7, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 31.0, 4662.0))
        addAll(listOf(4.0, 3.0, 1.0, 1.012, 6.74, 6.38, 5.65, 0.114, 22.5, 1.5, 0.2, 3002.0))
        add(2.0)
        addAll(listOf(0.717, 0.0, 1.0, 10.78))
        addAll(listOf(7.8, 1.0, 0.5, 4.9))
        add(3.0)
        addAll(listOf(0.0, 1.0, 0.25))
    }.toDoubleArray()

    @Test fun `every value lands in its place`() {
        val values = state()
        val s = decodeState(values + DoubleArray(20) { 7.0 }, values.size)
        with(s.telemetry) {
            assertEquals(RunMode.REPLAY, mode)
            assertEquals(1.5, hours, 0.0)
            assertEquals(12.0, endHours, 0.0)
            assertTrue(playing)
            assertEquals(-0.02, energyDriftPct, 0.0)
            assertEquals(0.11, angularMomentumDriftPct, 0.0)
            assertEquals(14.5, maxSpeedKms, 0.0)
            assertEquals(1.5, diskMassLunar, 0.0)
            assertEquals(1.01, moonSeedMassLunar, 0.0)
            assertEquals(21_000.0, peakTempK, 0.0)
            assertEquals(9.5, stepSeconds, 0.0)
            assertEquals(1.4, reach, 0.0)
            assertEquals(-2f, speed)
            assertEquals(32_768, particles)
            assertEquals(2, thermalStatus)
            assertEquals(-1.0, branchedAtHours, 0.0)
            assertEquals(ShockShare.PART, shockShare)
        }
        assertEquals(12.5, s.runHours, 0.0)
        assertEquals(24_000.0, s.runOutcome.peakTempK, 0.0)
        assertEquals(1.6, s.runOutcome.diskMassLunar, 0.0)
        assertEquals(0.03, s.runOutcome.energyDriftPct, 0.0)
        assertEquals(999_999_999_999, s.params.seed)
        assertNull(s.params.custom)
        assertEquals(8.5f, s.params.earthSpin)
        assertEquals(-2f, s.params.theiaSpin)
        assertFalse(s.params.shockEngine)
        assertTrue(s.params.realRock)
        assertFalse(s.params.small)
        assertEquals(65_536, s.autoParticles)
        assertEquals(1.18f, s.preview.angularMomentum)
        assertEquals(4, s.trackedId)
        assertEquals(CameraSnap.AUTO, s.camera)
        assertEquals(listOf("EARTH", "MOON-SEED"), s.bodies.map { it.name })
        assertEquals(BodyKind.MOON_SEED, s.bodies[1].kind)
        assertEquals(22.5, s.bodies[1].periodHours, 0.0)
        assertEquals(3002.0, s.bodies[1].meanTempK, 0.0)
        assertEquals(listOf(EventKind.PEAK_IMPACT, EventKind.RECOLLISION), s.bookmarks.map { it.kind })
        assertEquals(4.9, s.bookmarks[1].impactorMassLunar, 0.0)
        assertEquals(listOf(0f, 1f, 0.25f), s.shockCurve)
    }

    @Test fun `a slingshot launch comes through`() {
        val values = state(custom = true)
        val launch = decodeState(values, values.size).params.custom!!
        assertEquals(3f, launch.x)
        assertEquals(-0.5f, launch.vx)
    }

    @Test fun `two small worlds are not called Earth and Theia`() {
        val values = state(small = true)
        val s = decodeState(values, values.size)
        assertTrue(s.params.small)
        assertEquals(listOf("BIG WORLD", "MOON-SEED"), s.bodies.map { it.name })
        assertEquals("LITTLE WORLD", bodyName(BodyKind.IMPACTOR, 0, small = true))
    }

    @Test fun `a camera moved by hand matches no snap`() {
        val values = state(camera = CameraSnap.entries.size)
        assertNull(decodeState(values, values.size).camera)
    }

    @Test fun `a format that drifted apart is noticed`() {
        val values = state()
        assertThrows(IllegalStateException::class.java) { decodeState(values + 0.0, values.size + 1) }
    }

    @Test fun `overlay bits follow the native order`() {
        assertEquals(0.0, maskOf(emptySet()), 0.0)
        assertEquals(1.0, maskOf(setOf(Overlay.GRID)), 0.0)
        assertEquals(56.0, maskOf(setOf(Overlay.LABELS, Overlay.TRAILS, Overlay.SHOCKS)), 0.0)
    }
}
