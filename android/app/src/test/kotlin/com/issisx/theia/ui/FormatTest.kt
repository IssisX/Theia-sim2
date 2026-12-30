package com.issisx.theia.ui

import com.issisx.theia.model.BodyType
import com.issisx.theia.model.CustomLaunch
import com.issisx.theia.model.Encounter
import com.issisx.theia.model.GALAXIES
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.PlacedBody
import com.issisx.theia.model.SCENES
import com.issisx.theia.model.SUN_IN_EARTHS
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.Telemetry
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class FormatTest {
    @Test
    fun timeIsHoursAndMinutes() {
        assertEquals("0:00", formatHours(0.0))
        assertEquals("1:30", formatHours(1.5))
        assertEquals("0:59", formatHours(0.9999))
        assertEquals("24:05", formatHours(24.0 + 5.0 / 60.0))
        assertEquals("0:00", formatHours(-3.0))
        assertEquals("—", formatHours(Double.NaN))
    }

    @Test
    fun aSlowRunShowsItsSeconds() {
        val p = ImpactParams()
        assertEquals("running", runningText(1.5, 0.2, p))
        assertEquals("running", runningText(0.0, 0.0, p))
        assertEquals("and 36 seconds", runningText(0.51, 0.003, p))
        assertEquals("and 0 seconds", runningText(0.5, 0.003, p))
    }

    @Test
    fun aDayIsShortWhenThePlanetTurnsFast() {
        assertEquals("none", dayText(0f))
        assertEquals("48 h", dayText(0.5f))
        assertEquals("24 h", dayText(1f))
        assertEquals("9.6 h", dayText(2.5f))
        assertEquals("2.7 h", dayText(9f))
        assertEquals("−2.7 h", dayText(-9f))
    }

    @Test
    fun progressOutOfSightHasOneDecimal() {
        fun at(hours: Double, waiting: Boolean = false) = awayText(SimUiState(telemetry = Telemetry(hours = hours), waiting = waiting))
        assertEquals("0.0 h simulated", at(0.0))
        assertEquals("3.2 h simulated", at(3.21))
        assertEquals("124.0 h simulated", at(124.004))
        assertEquals("3.2 h simulated. Waiting for the charger: battery below 15 %", at(3.21, waiting = true))
    }

    @Test
    fun aPausedRunSaysHowFarContinueGoes() {
        val p = ImpactParams()
        assertEquals("Paused at 48 hours", pausedTitle(48.02, p))
        assertEquals("Continue goes on to 96 hours.", pausedText(48.02, 48, p))
        assertEquals("Continue goes on to 96 hours.", pausedText(47.99, 48, p))
        assertEquals("Continue goes on to 72 hours.", pausedText(48.0, 24, p))
        assertEquals("Continue lets it go on.", pausedText(48.0, 0, p))
        assertEquals(listOf("24 h", "48 h", "never"), SimUiState.PAUSE_CHOICES.map { pauseText(it, p) })
    }

    @Test
    fun savedRunsHaveASizeAndAProgress() {
        assertEquals("Saving 0 %", savingText(0f))
        assertEquals("Saving 45 %", savingText(0.449f))
        assertEquals("1 MB", formatBytes(12_000))
        assertEquals("842 MB", formatBytes(842_300_000))
        assertEquals("999 MB", formatBytes(999_499_999))
        assertEquals("1.0 GB", formatBytes(999_500_000))
        assertEquals("3.2 GB", formatBytes(3_210_000_000))
    }

    @Test
    fun driftKeepsItsSignAndFlagsAboveOnePercent() {
        assertEquals("+0.34 %", formatDrift(0.34))
        assertEquals("−0.05 %", formatDrift(-0.05))
        assertEquals("0.00 %", formatDrift(-0.0001))
        assertEquals("+12.3 %", formatDrift(12.34))
        assertEquals("+150 %", formatDrift(150.2))
        assertFalse(driftIsBad(1.0))
        assertTrue(driftIsBad(-1.01))
        assertTrue(driftIsBad(Double.NaN))
    }

    @Test
    fun percentagesAndCounts() {
        assertEquals("0 %", formatPercent(0.0))
        assertEquals("4.2 %", formatPercent(4.21))
        assertEquals("38 %", formatPercent(38.2))
        assertEquals("65,536", formatCount(65_536))
        assertEquals(listOf("Auto", "10k", "20k", "50k", "100k", "150k", "200k", "250k"), ImpactParams.PARTICLE_CHOICES.map(::particleLabel))
    }

    @Test
    fun parametersReadAsPlainWords() {
        assertEquals("×500", coolingValue(500f))
        assertEquals("×5,000", coolingValue(5000f))
        assertEquals("off", coolingValue(0f))
        assertEquals("13 %", shareText(0.13f))
        assertEquals("45°", angleText(45f))
    }

    @Test
    fun paceAndPeriod() {
        assertEquals(listOf("0.1×", "0.25×", "0.5×", "1×", "2×", "4×"), REPLAY_SPEEDS.map(::paceText))
        assertEquals(listOf("0.07×", "0.1×", "0.3×", "2.6×"), listOf(0.07f, 0.1f, 0.34f, 2.61f).map(::reachedText))
        assertEquals("unbound", formatPeriod(Double.POSITIVE_INFINITY))
        assertEquals("14.2 h", formatPeriod(14.2))
    }

    @Test
    fun savedRunsGetUniqueNames() {
        val p = ImpactParams()
        assertEquals("45° at 1.05×", defaultRunName(p, emptyList()))
        assertEquals("45° at 1.05× (3)", defaultRunName(p, listOf("45° at 1.05×", "45° at 1.05× (2)")))
        val aimed = p.copy(custom = CustomLaunch(3f, 1f, 0f, -1f, 0f, 0f))
        assertEquals("Slingshot run", defaultRunName(aimed, emptyList()))
    }

    @Test
    fun speedsAreInMilesPerHour() {
        assertEquals("21,900 mph", speedText(9.78f))
        assertEquals("9,780 mph", speedText(4.372f))
        assertEquals("0 mph", speedText(0f))
        assertEquals("—", mph(Float.NaN))
        assertEquals("22,400 mph", ratioText(1f, escapeKms = 10f))
        assertEquals("1.05×", ratioText(1.05f, escapeKms = 0f))
    }

    @Test
    fun smallWorldsAreMeasuredByThemselves() {
        val small = ImpactParams(small = true)
        assertEquals("17 %", massText(0.0284, small))
        assertEquals("0.03", massText(0.0284, ImpactParams()))
        assertEquals("1.62 Moons", massWithUnit(1.62, ImpactParams()))
        assertEquals("990 mi", distanceText(0.25, small))
        assertEquals("3.5 R⊕", distanceText(3.5, ImpactParams()))
        assertEquals("45° at 1.05×, small worlds", defaultRunName(small, emptyList()))
        assertEquals("45°, 1.05 × escape, little world 13 %", paramsSummary(small))
    }

    @Test
    fun scenesAreMeasuredInSunsEarthsAndMiles() {
        assertEquals(
            listOf("1 Sun", "0.10 Suns", "2.5 Suns", "40 Suns", "100,000 Suns", "4.3M Suns", "10M Suns"),
            listOf(1.0, 0.1, 2.5, 40.0, 1e5, 4.3e6, 1e7).map { weightText(it * SUN_IN_EARTHS) }.map { it.replace("2.50", "2.5") },
        )
        assertEquals(listOf("1 Earth", "0.05 Earths", "318 Earths"), listOf(1.0, 0.05, 318.0).map { weightText(it) })
        assertEquals("0.03 Suns", weightText(0.03 * SUN_IN_EARTHS, star = true))
        val scene = SCENES[0].params
        assertEquals(listOf("990 mi", "2.10M mi"), listOf(0.25, 530.0).map { distanceText(it, scene) })
        assertEquals(listOf("5,770 K", "1.00M K", "15.6M K"), listOf(5770.0, 999_600.0, 15.6e6).map(::temperatureText))
        assertEquals(listOf("21,900 mph", "136 million mph"), listOf(9.78f, 60_800f).map(::speedText))
    }

    @Test
    fun scenesReadAsPlainWords() {
        fun of(vararg types: BodyType) = sceneText(types.map { PlacedBody(it, 1f) })
        assertEquals("Black hole and star", of(BodyType.STAR, BodyType.HOLE))
        assertEquals("Two stars", of(BodyType.STAR, BodyType.STAR))
        assertEquals("Black hole, 2 stars and 3 planets", of(BodyType.HOLE, BodyType.STAR, BodyType.STAR, BodyType.PLANET, BodyType.PLANET, BodyType.PLANET))
        assertEquals("Black hole 100,000 Suns, star 1 Sun, nearest 4.41 million mi", paramsSummary(SCENES[0].params))
        assertEquals("Two stars, 1 Sun and 1 Sun, 5°, 1.00 × escape", paramsSummary(SCENES.single { it.name == "Suns merge" }.params))
    }

    @Test
    fun aSavedSceneIsCalledAsInTheList() {
        val scene = SCENES[1]
        assertEquals("Close shave", defaultRunName(scene.params.copy(seed = 8), emptyList()))
        assertEquals("Close shave (2)", defaultRunName(scene.params, listOf("Close shave")))
        assertEquals("Two stars", defaultRunName(ImpactParams(bodies = Encounter(BodyType.STAR, 1f, 2f, 33f, 1f).bodies()), emptyList()))
    }

    @Test
    fun galaxiesAreToldInMillionYearsAndLightYears() {
        val p = GALAXIES[0].params
        assertEquals(listOf("0", "170", "1,075", "—"), listOf(0.0, 3.4, 21.51, Double.NaN).map { clockText(it, p) })
        assertEquals("3:24", clockText(3.4, ImpactParams()))
        assertEquals(listOf("201 million years", "4:01 h"), listOf(p, ImpactParams()).map { clockWithUnit(4.03, it) })
        assertEquals(listOf("running", "and 370,000 years"), listOf(0.2, 0.01).map { runningText(3.4074, it, p) })
        assertEquals(listOf("50 million years", "750 million years", "1.2 billion years", "2 billion years"), listOf(1, 15, 24, 40).map { spanText(it, p) })
        assertEquals("Paused at 2.4 billion years", pausedTitle(48.02, p))
        assertEquals("Continue goes on to 4.8 billion years.", pausedText(48.02, 48, p))
        assertEquals("170 million years simulated", awayText(SimUiState(params = p, telemetry = Telemetry(hours = 3.4))))
        assertEquals("130,000 light-years", distanceText(1.93046e14, p))
        assertEquals(listOf("1.4 trillion Suns", "1.0 trillion Suns", "500 billion Suns"), listOf(1400.0, 1010.0, 500.0).map(::galaxyWeight))
        assertEquals("Two galaxies", sceneText(p.bodies))
        assertEquals("Two galaxies collide", defaultRunName(p, emptyList()))
    }

    private fun numbers(text: String) = numberRanges(text).map { text.substring(it.first, it.last + 1) }

    @Test
    fun numbersAreFoundForTheFixedWidthFace() {
        assertEquals(listOf("1.05", "21,500"), numbers("1.05 × escape (21,500 mph)"))
        assertEquals(listOf("45°", "0", "90"), numbers("Impact angle 45°, 0 is head-on and 90 is grazing"))
        assertEquals(listOf("−0.05", "1.05×"), numbers("−0.05 % at 1.05×"))
        assertEquals(listOf("65,536", "1:02"), numbers("65,536 particles at 1:02."))
        assertEquals(listOf("3"), numbers("clump-3"))
        assertEquals(emptyList<String>(), numbers("Trails"))
    }
}
