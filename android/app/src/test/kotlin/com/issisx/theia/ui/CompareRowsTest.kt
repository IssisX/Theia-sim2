package com.issisx.theia.ui

import com.issisx.theia.model.Experiment
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.OutcomeMetrics
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class CompareRowsTest {
    private val outcome = OutcomeMetrics(1.6, 7.0, 1.8, 11_000.0, 0.7, 0.99, 0.2, 0.04)
    private val a = Experiment(1, "a", 0, ImpactParams(), 65_536, 24.0, null, outcome)

    @Test
    fun identicalRunsHaveNoDifferences() {
        val b = a.copy(id = 2, name = "b")
        assertTrue((inputRows(a, b) + outcomeRows(a, b)).none { it.differs })
    }

    @Test
    fun onlyChangedLinesAreMarked() {
        val b = a.copy(params = a.params.copy(angleDeg = 20f), outcome = outcome.copy(energyDriftPct = 1.4))
        assertEquals(listOf("Impact angle"), inputRows(a, b).filter { it.differs }.map { it.label })
        val drift = outcomeRows(a, b).single { it.label == "Energy drift" }
        assertTrue(drift.differs)
        assertFalse(drift.badA)
        assertTrue(drift.badB)
    }
}
