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

    @Test fun `says what it does`() {
        val at = LabCell(3, 1)
        assertEquals("40° at 21,900 mph", labText(LabState(running = at), escapeKms = 9.31f))
        assertEquals("40° at 1.05×", labText(LabState(running = at), escapeKms = 0f))  // before the engine has told
        assertEquals("Waiting for the charger", labText(LabState(running = at, waiting = LabWait.CHARGER), 9.31f))
        assertEquals("Waiting: battery below 15 %", labText(LabState(running = at, waiting = LabWait.BATTERY), 9.31f))
        assertEquals("Theia 13 %, iron 30 %, Earth's day 2.7 h, cooling ×500", worldText(ImpactParams(earthSpin = 9f)))
        assertEquals("Theia 13 %, iron 30 %, cooling ×500, real rock", worldText(ImpactParams(realRock = true)))
    }

    @Test fun `the button says what it runs`() {
        val all = NightLab.cells.associateWith { result(1.0) }
        val some = all.entries.take(12).associate { it.toPair() }
        assertEquals("Run all 56", startText(emptySet(), emptyMap()))
        assertEquals("Run the other 44", startText(emptySet(), some))
        assertEquals("Run all 56 again", startText(emptySet(), all))
        assertEquals("Run this crash", startText(setOf(LabCell(0, 0)), some))
        assertEquals("Run these 3 crashes", startText(setOf(LabCell(0, 0), LabCell(1, 0), LabCell(2, 0)), all))
    }

    @Test fun `the page says what runs without a mark, and that is what runs`() {
        val all = NightLab.cells.associateWith { result(1.0) }
        for ((done, words) in listOf(0 to "all 56.", 1 to "the 55 that are still empty.", 55 to "the one that is still empty.", 56 to "all 56 again.")) {
            val results = all.entries.take(done).associate { it.toPair() }
            assertEquals("Tap the boxes you want. Tap none, and it runs $words", pickText(results))
            assertEquals(if (done == 56) 56 else 56 - done, NightLab.plan(emptySet(), results).size)
        }
    }

    @Test fun `says how long it takes, from the last crashes on this phone`() {
        fun crashes(vararg seconds: Double) = seconds.map {
            LabCrash(ImpactParams(), 12.0, it, OutcomeMetrics(1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0), Fate.BROKEN)
        }
        assertEquals("After the first crash you see here how long the rest takes.", durationText(LabState(), 56))
        val known = LabState(crashes(*DoubleArray(4) { 3000.0 }, *DoubleArray(10) { 236.0 }), left = 12)
        assertEquals("About 4 min each, 3 h 40 min in all.", durationText(known, 56))
        assertEquals("About 4 min.", durationText(known, 1))
        assertEquals("12 left, about 47 min.", leftText(known))
        assertEquals("The last one, about 4 min.", leftText(known.copy(left = 1)))
        assertEquals("12 left.", leftText(LabState(left = 12)))
        assertEquals(listOf("40 s", "2 min", "89 min", "1 h 30 min", "2 h"), listOf(40.0, 95.0, 5340.0, 5400.0, 7200.0).map(::timeText))
    }
}
