package com.issisx.theia.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class NightLabTest {
    private val world = ImpactParams(massRatio = 0.1f, earthSpin = 4f)

    private fun crash(cell: LabCell, round: Int = 0, disk: Double = 1.0, fate: Fate = Fate.BROKEN, of: ImpactParams = world) = LabCrash(
        NightLab.params(of, cell, round), 12.0, 200.0, OutcomeMetrics(disk, 5.0, 1.0, 9000.0, 0.5, 1.0, 0.1, 0.1), fate,
    )

    private fun body(kind: BodyKind, mass: Double, periapsis: Double, period: Double = 20.0) =
        Body(3, kind, "", mass, 10.0, 6.0, periapsis, 0.5, period, 0.0, 30.0, 3000.0)

    @Test fun `a map cut short still covers everything`() {
        val plan = NightLab.plan(emptySet(), emptyMap())
        assertEquals(NightLab.cells.size, plan.size)
        assertEquals(NightLab.cells.toSet(), plan.toSet())
        assertEquals(setOf(0, 2, 4, 6), plan.take(16).map { it.row }.toSet())
        assertEquals(setOf(0, 2, 4, 6), plan.take(16).map { it.column }.toSet())
        // Started again it goes on with the rest, and with nothing left it runs a second round, with other seeds.
        val done = plan.map(::crash)
        assertEquals(plan.drop(16), NightLab.plan(emptySet(), NightLab.map(done.take(16), world)))
        assertEquals(plan, NightLab.plan(emptySet(), NightLab.map(done, world)))
        assertEquals(world.seed + 1, NightLab.params(world, plan[0], round = 1).seed)
    }

    @Test fun `marked squares are all it runs, with a result or without`() {
        val marked = setOf(LabCell(5, 3), LabCell(2, 0), LabCell(3, 1))
        val done = NightLab.map(listOf(crash(LabCell(3, 1)), crash(LabCell(0, 0))), world)
        assertEquals(marked, NightLab.plan(marked, done).toSet())
        assertEquals(3, NightLab.plan(marked, done).size)
        assertEquals(54, NightLab.plan(emptySet(), done).size)
    }

    @Test fun `other planets have a map of their own`() {
        val cell = LabCell(3, 1)
        val crashes = listOf(crash(cell, disk = 1.0), crash(cell, 1, disk = 2.0), crash(cell, disk = 9.0, of = world.copy(earthSpin = 0f)))
        val result = NightLab.map(crashes, world).getValue(cell)
        assertEquals(2, result.crashes)
        assertEquals(1.5, result.diskMassLunar, 1e-9)
        // Angle, speed, seed, particles and engine are not what makes a world, and the lab has one engine for all.
        assertEquals(1, NightLab.map(crashes, world.copy(earthSpin = 0f, angleDeg = 3f, velocity = 2.7f, seed = 9, particles = 250_000, shockEngine = true)).size)
        assertTrue(NightLab.map(crashes, world.copy(coreFraction = 0.4f)).isEmpty())
        assertNull(NightLab.params(world.copy(custom = CustomLaunch(1f, 2f, 3f, 4f, 5f, 6f)), cell, 0).custom)
        assertFalse(NightLab.params(world.copy(shockEngine = true), cell, 0).shockEngine)
        // It always crashes Earth and Theia, also while two small worlds stand on the start page.
        assertEquals(NightLab.params(world, cell, 0), NightLab.params(world.copy(small = true), cell, 0))
    }

    @Test fun `runs with the rock of the setup, and each kind has a map of its own`() {
        val cell = LabCell(3, 1)
        val real = world.copy(realRock = true)
        assertTrue(NightLab.params(real, cell, 0).realRock)
        assertFalse(NightLab.params(world, cell, 0).realRock)
        val crashes = listOf(crash(cell, disk = 1.2), crash(cell, disk = 0.7, of = real))
        assertEquals(1.2, NightLab.map(crashes, world).getValue(cell).diskMassLunar, 1e-9)
        assertEquals(0.7, NightLab.map(crashes, real).getValue(cell).diskMassLunar, 1e-9)
    }

    @Test fun `knows what has become of Theia`() {
        val earth = body(BodyKind.EARTH, 75.0, 0.0)
        fun fate(vararg others: Body) = NightLab.fate(listOf(earth, *others), world)
        assertEquals(Fate.BROKEN, fate())
        assertEquals(Fate.BROKEN, fate(body(BodyKind.MOON_SEED, 1.2, 3.5)))
        assertEquals(Fate.GONE, fate(body(BodyKind.ESCAPING, 7.0, 1.0, Double.POSITIVE_INFINITY)))
        assertEquals(Fate.COMING_BACK, fate(body(BodyKind.CLUMP, 7.0, 1.2), body(BodyKind.MOON_SEED, 0.3, 4.0)))
        assertEquals(Fate.BROKEN, fate(body(BodyKind.MOON_SEED, 7.0, 6.0)))  // a whole moon stays in orbit
    }

    @Test fun `waits for the second hit but not forever`() {
        fun event(hours: Double, mass: Double) = Bookmark(hours, EventKind.RECOLLISION, 1f, mass)
        assertFalse(NightLab.judged(11.9, Fate.BROKEN, emptyList()))
        assertTrue(NightLab.judged(12.0, Fate.BROKEN, listOf(event(0.7, 10.0))))
        assertFalse(NightLab.judged(12.0, Fate.BROKEN, listOf(event(0.7, 10.0), event(8.0, 6.0))))
        assertTrue(NightLab.judged(14.0, Fate.BROKEN, listOf(event(0.7, 10.0), event(8.0, 6.0))))
        assertTrue(NightLab.judged(12.0, Fate.BROKEN, listOf(event(11.0, 0.2))))  // small pieces fall all the time
        assertFalse(NightLab.judged(20.0, Fate.COMING_BACK, emptyList()))
        assertTrue(NightLab.judged(23.6, Fate.COMING_BACK, emptyList()))
        assertTrue(NightLab.LAST < 24)  // where a run out of sight pauses by itself
    }

    @Test fun `needs the charger or the user's word, and some battery in any case`() {
        assertNull(Power(plugged = true, percent = 80).holdsBack(withoutCharger = false))
        assertEquals(LabWait.CHARGER, Power(plugged = false, percent = 80).holdsBack(withoutCharger = false))
        assertNull(Power(plugged = false, percent = 80).holdsBack(withoutCharger = true))
        assertEquals(LabWait.BATTERY, Power(plugged = false, percent = 14).holdsBack(withoutCharger = true))
        assertEquals(LabWait.BATTERY, Power(plugged = true, percent = 14).holdsBack(withoutCharger = false))
        // A single run out of sight needs no charger until the battery is low.
        assertFalse(Power(plugged = false, percent = 15).short)
        assertTrue(Power(plugged = false, percent = 14).short)
        assertFalse(Power(plugged = true, percent = 3).short)
    }
}
