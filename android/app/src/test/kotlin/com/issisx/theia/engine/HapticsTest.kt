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

    @Test fun `the harder, the longer, and it always ends`() {
        val lasts = listOf(0f, 0.3f, 0.6f, 1f).map { blowSteps(it).first.sum() }
        assertEquals(lasts.sorted().distinct(), lasts)
        assertTrue("$lasts", lasts.first() in 200..400 && lasts.last() in 1000..1500)
        assertEquals(lasts.last(), blowSteps(5f).first.sum())
    }
}
