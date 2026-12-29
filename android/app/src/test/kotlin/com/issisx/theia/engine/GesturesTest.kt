package com.issisx.theia.engine

import org.junit.Assert.assertEquals
import org.junit.Test

class GesturesTest {
    private val log = mutableListOf<String>()
    private val gestures = Gestures(object : Gestures.Output {
        override fun down(x: Float, y: Float) { log += "down $x $y" }
        override fun move(x: Float, y: Float) { log += "move $x $y" }
        override fun up(vx: Float, vy: Float, tapped: Boolean) { log += "up $vx $vy" + if (tapped) ", a tap" else "" }
        override fun pinch(scale: Float, dx: Float, dy: Float) { log += "pinch $scale $dx $dy" }
    })

    @Test fun `one finger orbits and flings`() {
        gestures.firstDown(10f, 20f)
        gestures.moved(floatArrayOf(15f), floatArrayOf(25f))
        gestures.lastUp(300f, -40f)
        assertEquals(listOf("down 10.0 20.0", "move 15.0 25.0", "up 300.0 -40.0"), log)
    }

    @Test fun `a second finger ends the orbit and starts a pinch`() {
        gestures.firstDown(0f, 0f)
        gestures.fingersChanged(floatArrayOf(0f, 100f), floatArrayOf(0f, 0f))
        gestures.moved(floatArrayOf(-50f, 150f), floatArrayOf(10f, 10f))
        assertEquals(listOf("down 0.0 0.0", "up 0.0 0.0", "pinch 2.0 0.0 10.0"), log)
    }

    @Test fun `the finger left over after a pinch does nothing`() {
        gestures.firstDown(0f, 0f)
        gestures.fingersChanged(floatArrayOf(0f, 100f), floatArrayOf(0f, 0f))
        log.clear()
        gestures.fingersChanged(floatArrayOf(100f), floatArrayOf(0f))
        gestures.moved(floatArrayOf(400f), floatArrayOf(300f))
        gestures.lastUp(900f, 900f)
        assertEquals(emptyList<String>(), log)
        gestures.firstDown(1f, 2f)
        assertEquals(listOf("down 1.0 2.0"), log)
    }

    @Test fun `adding a third finger does not jump`() {
        gestures.firstDown(0f, 0f)
        gestures.fingersChanged(floatArrayOf(0f, 100f), floatArrayOf(0f, 0f))
        gestures.fingersChanged(floatArrayOf(0f, 100f, 500f), floatArrayOf(0f, 0f, 700f))
        log.clear()
        gestures.moved(floatArrayOf(0f, 100f, 500f), floatArrayOf(0f, 0f, 700f))
        assertEquals(listOf("pinch 1.0 0.0 0.0"), log)
    }

    @Test fun `fingers on one spot cannot blow up the zoom`() {
        gestures.firstDown(0f, 0f)
        gestures.fingersChanged(floatArrayOf(50f, 50f), floatArrayOf(50f, 50f))
        log.clear()
        gestures.moved(floatArrayOf(0f, 100f), floatArrayOf(50f, 50f))
        assertEquals(listOf("pinch 1.0 0.0 0.0"), log)
    }

    private var taps = 0
    private val tapping = Gestures(object : Gestures.Output {
        override fun down(x: Float, y: Float) = Unit
        override fun move(x: Float, y: Float) = Unit
        override fun up(vx: Float, vy: Float, tapped: Boolean) { log += "up $vx $vy" + if (tapped) ", a tap" else "" }
        override fun pinch(scale: Float, dx: Float, dy: Float) = Unit
    }, slop = 20f) { taps++ }

    @Test fun `a short still touch is a tap and does not spin the view`() {
        tapping.firstDown(100f, 100f, atMillis = 1000)
        tapping.moved(floatArrayOf(110f), floatArrayOf(105f))
        tapping.lastUp(80f, 40f, atMillis = 1120)
        assertEquals(1, taps)
        assertEquals(listOf("up 0.0 0.0, a tap"), log)
    }

    @Test fun `drags, long presses, pinches and canceled touches are not taps`() {
        tapping.firstDown(100f, 100f, atMillis = 0)
        tapping.moved(floatArrayOf(160f), floatArrayOf(100f))
        tapping.moved(floatArrayOf(100f), floatArrayOf(100f))
        tapping.lastUp(0f, 0f, atMillis = 100)

        tapping.firstDown(100f, 100f, atMillis = 0)
        tapping.lastUp(0f, 0f, atMillis = 900)

        tapping.firstDown(100f, 100f, atMillis = 0)
        tapping.fingersChanged(floatArrayOf(100f, 200f), floatArrayOf(100f, 100f))
        tapping.fingersChanged(floatArrayOf(100f), floatArrayOf(100f))
        tapping.lastUp(0f, 0f, atMillis = 100)

        tapping.firstDown(100f, 100f, atMillis = 0)
        tapping.canceled()
        assertEquals(0, taps)
        assertEquals("and the engine hears the same", List(4) { "up 0.0 0.0" }, log)
    }
}
