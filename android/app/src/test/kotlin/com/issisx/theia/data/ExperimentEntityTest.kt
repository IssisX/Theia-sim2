package com.issisx.theia.data

import com.issisx.theia.model.CustomLaunch
import com.issisx.theia.model.Experiment
import com.issisx.theia.model.Fate
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.LabCell
import com.issisx.theia.model.LabCrash
import com.issisx.theia.model.NightLab
import com.issisx.theia.model.OutcomeMetrics
import com.issisx.theia.model.SCENES
import com.issisx.theia.model.ShockShare
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ExperimentEntityTest {
    // Every value differs, so two swapped columns cannot cancel out.
    private val run = Experiment(
        id = 7,
        name = "Grazing",
        savedAtMillis = 1_800_000_000_123,
        params = ImpactParams(
            angleDeg = 41f, velocity = 1.2f, massRatio = 0.14f, coreFraction = 0.31f, coolingBoost = 450f,
            seed = 1L shl 40, particles = 16_384, custom = CustomLaunch(1f, 2f, 3f, 4f, 5f, 6f),
            earthSpin = 7.5f, theiaSpin = -3f, shockEngine = true, realRock = true, small = true,
        ),
        particles = 32_768,
        hours = 21.5,
        branchedAtHours = 3.25,
        outcome = OutcomeMetrics(1.1, 2.2, 3.3, 4400.0, 5.5, 6.6, 7.7, 8.8, 9.9, 10.1),
        shockShare = ShockShare.PART,
    )

    @Test fun `a run survives storage unchanged`() {
        assertEquals(run, run.toEntity().toModel())
    }

    @Test fun `a run knows the size of its file and that an early one has none`() {
        assertEquals(run.copy(fileBytes = 5_000), run.toEntity().toModel(fileBytes = 5_000))
        assertEquals(0L, run.copy(fileBytes = 5_000).toEntity().toModel().fileBytes)
    }

    @Test fun `columns hold the values they are named after`() {
        val row = run.toEntity()
        assertEquals(7L, row.id)
        assertEquals("Grazing", row.name)
        assertEquals(1_800_000_000_123, row.savedAtMillis)
        assertEquals(ParamColumns(41f, 1.2f, 0.14f, 0.31f, 450f, 1L shl 40, 16_384, 7.5f, -3f, true, ""), row.params)
        assertEquals(LaunchColumns(1f, 2f, 3f, 4f, 5f, 6f), row.custom)
        assertEquals(32_768, row.particles)
        assertEquals(21.5, row.hours, 0.0)
        assertEquals(3.25, row.branchedAtHours!!, 0.0)
        assertEquals(2, row.shockShare)
        assertTrue(row.realRock)
        assertEquals(OutcomeColumns(1.1, 2.2, 3.3, 4400.0, 5.5, 6.6, 7.7, 8.8, 9.9, 10.1), row.outcome)
    }

    @Test fun `every ready-made scene comes back to the last digit`() {
        for (scene in SCENES) {
            val saved = run.copy(params = scene.params.calculatedLike(run.params))
            assertEquals(saved, saved.toEntity().toModel())
        }
    }

    @Test fun `a plain run has no launch and no branch time`() {
        val plain = run.copy(params = ImpactParams(), branchedAtHours = null, shockShare = ShockShare.NONE)
        val row = plain.toEntity()
        assertNull(row.custom)
        assertNull(row.branchedAtHours)
        assertEquals(plain, row.toModel())
    }

    @Test fun `an undefined result is stored as zero`() {
        val odd = run.copy(outcome = run.outcome.copy(diskIronPct = Double.NaN))
        assertEquals(0.0, odd.toEntity().outcome.diskIronPct, 0.0)
    }

    @Test fun `a crash of the lab comes back as it was`() {
        val crash = LabCrash(NightLab.params(ImpactParams(earthSpin = -3.5f), LabCell(4, 1), 2), 12.3, 217.5, run.outcome, Fate.COMING_BACK)
        assertEquals(crash, crash.toEntity().toModel())
        assertEquals(0L, crash.toEntity().id)
        val real = crash.copy(params = crash.params.copy(realRock = true))
        assertEquals(real, real.toEntity().toModel())
    }
}
