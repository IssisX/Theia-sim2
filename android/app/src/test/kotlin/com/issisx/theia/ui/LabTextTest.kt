package com.issisx.theia.ui

import com.issisx.theia.model.Fate
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.LabCell
import com.issisx.theia.model.LabCrash
import com.issisx.theia.model.LabResult
import com.issisx.theia.model.LabState
import com.issisx.theia.model.LabWait
import com.issisx.theia.model.NightLab
import com.issisx.theia.model.OutcomeMetrics
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class LabTextTest {
    private fun result(disk: Double, fate: Fate = Fate.BROKEN) = LabResult(1, disk, 0.4, 5.0, 1.0, fate)

    @Test fun `a square says what is left in orbit or where Theia went`() {
        assertEquals("1.6", squareText(result(1.62)))
        assertEquals("gone", squareText(result(1.62, Fate.GONE)))
        assertEquals("back", squareText(result(1.62, Fate.COMING_BACK)))
        assertTrue(makesMoon(result(1.0)))
        assertFalse(makesMoon(result(0.9)))
        assertFalse(makesMoon(result(5.0, Fate.COMING_BACK)))
    }

    @Test fun `says what it does and how far it is`() {
        val at = LabCell(3, 1)
        assertEquals("40° at 1.05×", labText(LabState(running = at)))
        assertEquals("Waiting for the charger", labText(LabState(running = at, waiting = LabWait.CHARGER)))
        assertEquals("Waiting: battery below 15 %", labText(LabState(running = at, waiting = LabWait.BATTERY)))
        val world = ImpactParams()
        fun crashes(n: Int, seconds: Double) = List(n) {
            LabCrash(NightLab.params(world, NightLab.cells[it % 56], it / 56), 12.0, seconds, OutcomeMetrics(1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0), Fate.BROKEN)
        }
        assertEquals("0 of 56 done.", tally(LabState(), world))
        assertEquals("12 of 56 done, 4 min each.", tally(LabState(crashes(12, 236.0)), world))
        assertEquals("60 crashes, 40 s each.", tally(LabState(crashes(60, 40.0)), world))
        assertEquals("Theia 13 %, iron 30 %, Earth's day 2.7 h, cooling ×500", worldText(world.copy(earthSpin = 9f)))
    }
}
