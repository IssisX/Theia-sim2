package com.issisx.theia.engine

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class HapticsTest {
    @Test fun `quiet planets are not felt`() {
        assertEquals(0, rumbleAmplitude(0f))
        assertEquals(0, rumbleAmplitude(0.1f))
        assertEquals(0, rumbleAmplitude(Float.NaN))
    }

    @Test fun `a stronger shock rumbles harder, within the limits`() {
        val steps = (11..100).map { rumbleAmplitude(it / 100f) }
        assertEquals(steps.sorted(), steps)
        assertTrue(steps.first() >= 1)
        assertEquals(162, rumbleAmplitude(1f))
        assertEquals(162, rumbleAmplitude(9f))
    }

    @Test fun `a blow starts at its peak and dies away`() {
        for (strength in listOf(-1f, 0f, 0.3f, 1f, 5f)) {
            val (timings, amplitudes) = blowSteps(strength)
            assertEquals(timings.size, amplitudes.size)
            assertTrue(amplitudes.all { it in 1..255 })
            assertEquals(amplitudes.max(), amplitudes.first())
            assertEquals(amplitudes.min(), amplitudes.last())
        }
        assertTrue(blowSteps(1f).second.first() > blowSteps(0.2f).second.first())
    }
}
