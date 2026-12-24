package com.issisx.theia.engine

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class HapticsTest {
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

    @Test fun `a blow is over in half a second`() {
        assertEquals(500, blowSteps(1f).first.sum())
    }
}
