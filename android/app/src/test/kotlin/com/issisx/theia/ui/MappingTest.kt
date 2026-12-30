package com.issisx.theia.ui

import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.SimActions
import java.lang.reflect.Proxy
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class MappingTest {
    private val scales = listOf(ANGLE_SCALE, VELOCITY_SCALE, MASS_SCALE, CORE_SCALE, COOLING_SCALE, SPIN_SCALE)

    @Test
    fun slidersReachBothEndsAndStayInRange() {
        for (scale in scales) {
            assertEquals(scale.range.start, scale.value(0f), 1e-4f)
            assertEquals(scale.range.endInclusive, scale.value(1f), 1e-4f)
            assertEquals(scale.range.start, scale.value(-2f), 1e-4f)
            assertEquals(scale.range.endInclusive, scale.value(9f), 1e-4f)
        }
    }

    @Test
    fun sliderPositionRoundTripsTheDefaults() {
        val p = ImpactParams()
        val pairs = listOf(
            ANGLE_SCALE to p.angleDeg, VELOCITY_SCALE to p.velocity, MASS_SCALE to p.massRatio,
            CORE_SCALE to p.coreFraction, SPIN_SCALE to p.earthSpin, COOLING_SCALE to p.coolingBoost,
        )
        for ((scale, value) in pairs) assertEquals(value, scale.value(scale.fraction(value)), 1e-4f)
    }

    @Test
    fun coolingDefaultSitsNearTheMiddle() {
        assertEquals(0.46f, COOLING_SCALE.fraction(500f), 0.02f)
    }

    @Test
    fun steppersMoveOneGridStepAndStopAtTheLimits() {
        assertEquals(46f, ANGLE_SCALE.step(45f, 1), 1e-4f)
        assertEquals(1.06f, VELOCITY_SCALE.step(1.05f, 1), 1e-4f)
        assertEquals(1.04f, VELOCITY_SCALE.step(1.05f, -1), 1e-4f)
        assertEquals(85f, ANGLE_SCALE.step(85f, 1), 1e-4f)
        assertEquals(0f, ANGLE_SCALE.step(0f, -1), 1e-4f)
        assertFalse(ANGLE_SCALE.canStep(85f, 1))
        assertFalse(ANGLE_SCALE.canStep(0f, -1))
        assertTrue(ANGLE_SCALE.canStep(0f, 1))
    }

    @Test
    fun spinStepsThroughNoneInBothDirections() {
        assertEquals(0f, SPIN_SCALE.step(0.5f, -1), 1e-4f)
        assertEquals(-0.5f, SPIN_SCALE.step(0f, -1), 1e-4f)
        assertEquals(0f, SPIN_SCALE.step(-0.5f, 1), 1e-4f)
        assertEquals("none", dayText(SPIN_SCALE.value(0.5f)))
    }

    @Test
    fun steppersSnapValuesThatAreOffTheGrid() {
        assertEquals(46f, ANGLE_SCALE.step(45.4f, 1), 1e-4f)
        assertEquals(45f, ANGLE_SCALE.step(45.4f, -1), 1e-4f)
    }

    @Test
    fun coolingStepsAreSymmetricAcrossTheirBoundaries() {
        assertEquals(90f, COOLING_SCALE.step(100f, -1), 1e-3f)
        assertEquals(100f, COOLING_SCALE.step(90f, 1), 1e-3f)
        assertEquals(950f, COOLING_SCALE.step(1000f, -1), 1e-3f)
        assertEquals(1250f, COOLING_SCALE.step(1000f, 1), 1e-3f)
        assertEquals(0f, COOLING_SCALE.step(10f, -1), 1e-3f)
    }

    @Test
    fun everyStopOfThePaceSliderChangesThePace() {
        for (reach in listOf(0.0, 0.01, 0.06, 0.5, 1.2, 4.0, 30.0)) {
            val stops = paceStops(reach)
            assertEquals("full speed at the end", FULL_PACE, paceFromFraction(1f, stops), 1e-4f)
            for (stop in stops) assertEquals(stop, paceFromFraction(paceFraction(stop, stops), stops), 1e-4f)
            // Nothing between the paces the phone holds and full speed: no dead zone.
            if (reach > 0) assertTrue(stops.dropLast(1).all { it < reach })
        }
        assertTrue("slow motion stays on offer with many particles", paceStops(0.06).size > 2)
        assertEquals("out of reach is full speed", 1f, paceFraction(2f, paceStops(1.2)), 1e-4f)
        assertEquals("Max", paceText(FULL_PACE))
    }

    @Test
    fun theOpenFoldGetsTheOpenLayoutAtEveryScreenZoom() {
        for (pxPerDp in listOf(2f, 2.625f, 3.1f, 3.5f, 4.5f)) {
            assertTrue(isOpenShape(1856, 2160, pxPerDp))
            assertTrue(isOpenShape(2160, 1856, pxPerDp))
            assertFalse(isOpenShape(968, 2376, pxPerDp))
            // Half of the open screen, beside another app.
            assertFalse(isOpenShape(920, 2160, pxPerDp))
            assertTrue(isOpenShape(1856, 1070, pxPerDp))
        }
        assertTrue("a tablet held upright", isOpenShape(1200, 1920, 2f))
        assertFalse("an ordinary phone", isOpenShape(1080, 2340, 2.625f))
    }

    @Test
    fun reachedPaceShowsOnlyWhenThePhoneFallsShort() {
        assertEquals(0.3f, reachedPace(0.06, 4f)!!, 1e-4f)
        assertEquals(null, reachedPace(0.2, 1f))
        assertEquals(null, reachedPace(0.19, 1f))
        assertEquals("nothing measured yet", null, reachedPace(0.0, 1f))
    }

    @Test
    fun particleSliderStopsAtEveryChoice() {
        for (count in ImpactParams.PARTICLE_CHOICES) assertEquals(count, particlesFromFraction(particleFraction(count)))
        assertEquals(0, particlesFromFraction(-1f))
        assertEquals(ImpactParams.PARTICLE_CHOICES.last(), particlesFromFraction(2f))
        assertEquals("not on the list", 50_000, particlesFromFraction(particleFraction(65_536)))
    }

    @Test
    fun aTapOnThePictureHidesAndShowsTheControls() {
        val memory = UiMemory()
        memory.open(Page.LOOK)
        memory.tapPicture()
        assertTrue(memory.hidden)
        memory.tapPicture()
        assertFalse(memory.hidden)
        assertEquals("the page is still there", Page.LOOK, memory.page)
    }

    @Test
    fun aTapUnfoldsTheControlsBeforeItHidesThem() {
        val memory = UiMemory()
        memory.folded = true
        memory.tapPicture()
        assertEquals(false to false, memory.folded to memory.hidden)
        memory.tapPicture()
        assertTrue(memory.hidden)
    }

    @Test
    fun aStartClosesTheOpenLine() {
        val memory = UiMemory()
        memory.item = Item.MASS
        memory.follow(staged = true)
        assertEquals("kept when the window is made anew", Item.MASS, memory.item)
        memory.follow(staged = false)
        assertEquals(null, memory.item)
        memory.toggle(Item.PARTICLES)
        memory.follow(staged = false)
        assertEquals(Item.PARTICLES, memory.item)
    }

    @Test
    fun aPageOpensAndClosesWithTheSameButton() {
        val memory = UiMemory()
        memory.open(Page.DATA)
        assertEquals(Page.DATA, memory.page)
        memory.open(Page.RUNS)
        assertEquals(Page.RUNS, memory.page)
        memory.open(Page.RUNS)
        assertEquals(Page.HOME, memory.page)
    }

    @Test
    fun aReplayAtRestWaitsForThePlayButtonWhateverIsChosen() {
        val asked = mutableListOf<String>()
        val actions = Proxy.newProxyInstance(SimActions::class.java.classLoader, arrayOf(SimActions::class.java)) { _, what, with ->
            asked += what.name + with.orEmpty().toList()
            null
        } as SimActions
        val memory = UiMemory()
        memory.chooseReplay(-1, 1f, playing = false, actions)
        memory.chooseReplay(1, 2f, playing = false, actions)
        memory.chooseReplay(-1, 0.5f, playing = false, actions)
        assertEquals("nothing plays by itself", emptyList<String>(), asked)
        assertEquals("and the play button knows", -1 to 0.5f, memory.replayDirection to memory.replaySpeed)
        memory.chooseReplay(1, 0.5f, playing = true, actions)
        assertEquals("one that plays turns around", listOf("replay[0.5]"), asked)
    }

    @Test
    fun timelineMapsPixelsToHours() {
        assertEquals(0.0, hoursAt(-5f, 100f, 8.0), 1e-9)
        assertEquals(4.0, hoursAt(50f, 100f, 8.0), 1e-9)
        assertEquals(8.0, hoursAt(500f, 100f, 8.0), 1e-9)
        assertEquals(0.0, hoursAt(50f, 0f, 8.0), 1e-9)
    }

    @Test
    fun draggingAwayFromTheBarSlowsTheScrub() {
        assertEquals(1f, scrubFactor(0f), 0f)
        assertEquals(0.25f, scrubFactor(50f), 0f)
        assertEquals(0.1f, scrubFactor(200f), 0f)
        assertEquals(5.0, scrubStep(4.0, 12.5f, 100f, 8.0, 1f), 1e-9)
        assertEquals(4.1, scrubStep(4.0, 12.5f, 100f, 8.0, 0.1f), 1e-6)
        assertEquals(8.0, scrubStep(7.9, 100f, 100f, 8.0, 1f), 1e-9)
        assertEquals(0.0, scrubStep(0.1, -100f, 100f, 8.0, 1f), 1e-9)
    }

    @Test
    fun labelsDoNotOverlapOrLeaveTheBar() {
        val widths = listOf(60f, 60f, 60f)
        val left = placeLabels(listOf(5f, 20f, 298f), widths, 300f, 8f)
        assertTrue(left[0] >= 0f)
        for (i in 1 until left.size) assertTrue(left[i] >= left[i - 1] + widths[i - 1] + 8f - 1e-3f)
        assertTrue(left.last() + widths.last() <= 300f + 1e-3f)
        assertEquals(listOf(120f), placeLabels(listOf(150f), listOf(60f), 300f, 8f))
    }

    @Test
    fun crowdedBarsKeepTheStrongestLabelsInTimeOrder() {
        val kept = fittingLabels(listOf(0.2f, 1f, 0.5f, 0.9f), List(4) { 100f }, 220f, 8f)
        assertEquals(listOf(1, 3), kept)
        assertEquals(listOf(0, 1), fittingLabels(listOf(0.1f, 0.2f), listOf(50f, 50f), 220f, 8f))
    }

    @Test
    fun tapsSnapToTheNearestEventWithinReach() {
        assertEquals(1, nearestMark(52f, listOf(10f, 50f, 58f), 10f))
        assertEquals(-1, nearestMark(30f, listOf(10f, 50f), 10f))
        assertEquals(-1, nearestMark(30f, emptyList(), 10f))
    }

    @Test
    fun legendsAreKeysOrScales() {
        assertTrue(isCategorical(3, listOf("Solid", "Melt", "Vapor")))
        assertTrue(isCategorical(4, listOf("Star 1, outside", "Star 1, core", "Star 2, outside", "Star 2, core")))
        assertFalse(isCategorical(4, listOf("300 K", "3,000 K", "6,000 K", "10,000 K")))
        assertFalse(isCategorical(4, listOf("Slow", "Fast")))
    }

    @Test
    fun comparisonBarsAreRelativeToTheLarger() {
        assertEquals(1f to 0.5f, barFractions(2.0, 1.0))
        assertEquals(0f to 0f, barFractions(0.0, 0.0))
        assertEquals(0f to 1f, barFractions(Double.NaN, 3.0))
    }
}
