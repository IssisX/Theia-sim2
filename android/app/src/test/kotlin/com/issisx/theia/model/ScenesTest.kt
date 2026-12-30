package com.issisx.theia.model

import com.issisx.theia.model.Pass.End
import com.issisx.theia.ui.HOLE_SCALE
import com.issisx.theia.ui.LIGHT_HOLE_SCALE
import com.issisx.theia.ui.PLANET_SCALE
import com.issisx.theia.ui.STAR_SCALE
import com.issisx.theia.ui.massAt
import com.issisx.theia.ui.powerOf
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.abs

class ScenesTest {
    private val star = PlacedBody(BodyType.STAR, 1f)
    private val hole = PlacedBody(BodyType.HOLE, 100_000f)

    /** What scenario.h takes. Anything else it would change, and the app would wait for its own numbers forever. */
    private fun assertStaged(what: String, bodies: List<PlacedBody>) {
        val stars = bodies.any { it.type == BodyType.STAR }
        assertTrue(what, bodies.size in 1..8 && bodies.any { it.type != BodyType.HOLE } && bodies.count { it.type == BodyType.HOLE } <= 4)
        for (b in bodies) {
            val most = when (b.type) {
                BodyType.PLANET -> 0.01..8.0
                BodyType.STAR -> 0.1..60.0
                BodyType.HOLE -> if (stars) 1e-6..2e7 else 1e-6..10.0
                BodyType.GALAXY -> 1.0..1e5
            }
            assertTrue("$what: $b", b.mass.toDouble() in most)
            assertTrue("$what: $b", listOf(b.x, b.y, b.z).all { abs(it) <= 1500f } && listOf(b.vx, b.vy, b.vz).all { abs(it) <= 300f })
        }
    }

    @Test fun `every ready-made scene is one that the engine takes as it is`() {
        val all = SCENES + SANDBOXES
        for (scene in all) assertStaged(scene.name, scene.params.bodies)
        assertEquals(all.size, all.map { it.name }.distinct().size)
        assertEquals(all.size, all.map { it.leaves }.distinct().size)
    }

    @Test fun `a ready-made scene stays one with another seed, particle count, engine and kind of rock`() {
        val all = PRESETS + SCENES + SANDBOXES
        for (scene in SCENES + SANDBOXES) assertEquals(listOf(scene), all.filter { it.fits(scene.params.copy(seed = 7, particles = 250_000, shockEngine = true, realRock = true)) })
    }

    @Test fun `the sliders show what a ready-made scene is made of, and moving one back finds it again`() {
        for (scene in SCENES) {
            val pass = Pass.of(scene.params.bodies)
            val hit = Encounter.of(scene.params.bodies)
            assertTrue(scene.name, (pass == null) != (hit == null))
            val again = pass?.copy(closest = Math.round(pass.closest * 100) / 100f, speed = Math.round(pass.speed * 100) / 100f)?.bodies()
                ?: hit!!.copy(angleDeg = Math.round(hit.angleDeg).toFloat(), speed = Math.round(hit.speed * 100) / 100f).bodies()
            assertTrue(scene.name, scene.fits(scene.params.copy(bodies = again)))
        }
    }

    @Test fun `how near and how fast something passes a hole is the same told by places`() {
        var slow = 0
        for ((holes, other, mass) in listOf(
            Triple(listOf(10f, 1e3f, 1e5f, 1e6f, 1e7f), BodyType.STAR, 1f), Triple(listOf(1e4f, 1e6f), BodyType.STAR, 20f),
            Triple(listOf(1e-5f, 9.55e-4f, 1f), BodyType.PLANET, 1f),
        )) for (hole in holes) for (closest in listOf(0.08f, 0.22f, 0.5f, 1f, 1.8f)) for (speed in listOf(0.1f, 0.5f, 1f, 2f)) {
            val pass = Pass(hole, other, mass, closest, speed)
            assertStaged("$pass", pass.bodies())
            val told = Pass.of(pass.bodies())!!
            assertEquals("$pass", closest, told.closest, 0.004f + 0.01f * closest)
            // From so far out nothing slower than this misses the hole by as much.
            if (told.speed > speed + 0.005f) slow++ else assertEquals("$pass", speed, told.speed, 0.005f)
            assertEquals(listOf(hole, mass), listOf(told.hole, told.mass))
        }
        assertTrue("$slow", slow in 1..80)
    }

    @Test fun `angle and speed of a collision are the same told by places`() {
        for ((a, b) in listOf(1f to 1f, 10f to 1f, 0.3f to 40f)) for (angle in listOf(0f, 5f, 45f, 80f)) for (speed in listOf(0.6f, 1f, 1.5f, 5f)) {
            val hit = Encounter(BodyType.STAR, a, b, angle, speed)
            assertStaged("$hit", hit.bodies())
            val told = Encounter.of(hit.bodies())!!
            assertEquals("$hit", angle, told.angleDeg, 0.3f)
            assertEquals("$hit", speed, told.speed, 0.005f)
        }
        val planets = Encounter(BodyType.PLANET, 1f, 0.5f, 30f, 1.2f)
        assertEquals(30f, Encounter.of(planets.bodies())!!.angleDeg, 0.3f)
    }

    @Test fun `other scenes are neither a pass nor a collision`() {
        for (bodies in listOf(emptyList(), listOf(star), listOf(hole), listOf(hole, star, star), listOf(hole, hole), listOf(star, star, star))) {
            assertNull(Pass.of(bodies))
            assertNull(Encounter.of(bodies))
        }
    }

    @Test fun `what becomes of it is what tests came to`() {
        fun end(hole: Float, closest: Float) = Pass(hole, BodyType.STAR, 1f, closest, 1f).end
        assertEquals(listOf(End.TORN, End.TORN, End.SHAVED, End.SHAVED, End.WHOLE), listOf(0.22f, 0.5f, 0.72f, 1f, 1.5f).map { end(1e5f, it) })
        assertEquals("near the greatest holes nothing is left to be torn", End.SWALLOWED, end(1e7f, 0.3f))
        assertEquals(End.TORN, end(4.3e6f, 0.5f))
        assertEquals("a hole so light has next to no horizon", End.TORN, Pass(1e-3f, BodyType.PLANET, 1f, 0.1f, 1f).end)
    }

    @Test fun `the marks on both sliders agree`() {
        for (hole in listOf(1e3f, 1e5f, 1e6f, 4.3e6f)) for (closest in listOf(0.1f, 0.2f, 0.3f, 0.5f)) {
            val pass = Pass(hole, BodyType.STAR, 1f, closest, 1f)
            assertEquals("$pass", closest in (pass.tearing ?: 9f..9f), pass.end == End.TORN)
            assertEquals("$pass", hole <= pass.heaviest, pass.end == End.TORN)
            assertEquals(End.TORN, pass.copy(hole = pass.heaviest * 0.99f).end)
            assertEquals(End.SWALLOWED, pass.copy(hole = pass.heaviest * 1.01f).end)
        }
        assertNull("too great to tear any of it", Pass(1.5e7f, BodyType.STAR, 1f, 0.3f, 1f).tearing)
    }

    @Test fun `a scene survives the settings to the last digit`() {
        val odd = listOf(PlacedBody(BodyType.PLANET, 0.0123f, 1f / 3, -1e-20f, 1489.99f, 1e9f, -2f / 3, Float.MIN_VALUE, 0.7f, 1439), hole, star)
        assertEquals(odd, PlacedBody.read(PlacedBody.write(odd)))
        assertEquals("as builds up to 250 wrote it", listOf(hole.copy(x = 2f), star.copy(vz = -1f)), PlacedBody.read("HOLE 100000.0 0.3 2.0 0.0 0.0 0.0 0.0 0.0;STAR 1.0 0.3 0.0 0.0 0.0 0.0 0.0 -1.0"))
        assertEquals("", PlacedBody.write(emptyList()))
        for (broken in listOf("", " ", ";", "STAR", "STAR 1 2 3", "COMET 1 0.3 0 0 0 0 0 0", "STAR one 0.3 0 0 0 0 0 0", "STAR 1 0.3 0 0 0 0 0 0; HOLE 5", "STAR 1 0.3 0 0 0 0 0 0 0 0")) {
            assertEquals(broken, emptyList<PlacedBody>(), PlacedBody.read(broken))
        }
    }

    @Test fun `the engine gets the numbers of a body in the order in which it reads them`() {
        val body = PlacedBody(BodyType.HOLE, 1f, 3f, 4f, 5f, 6f, 7f, 8f, iron = 2f, told = 9)
        assertEquals(List(PlacedBody.NUMBERS - 1) { it + 1f }, body.numbers)
        assertEquals(body, PlacedBody.of(BodyType.HOLE.ordinal, body.numbers))
    }

    @Test fun `each mass has its place on a slider and comes back from it as a round number`() {
        for ((scale, masses) in listOf(
            HOLE_SCALE to listOf(10.0, 1e5, 4.3e6, 1e7), STAR_SCALE to listOf(0.1, 1.0, 10.0, 60.0),
            LIGHT_HOLE_SCALE to listOf(1.0, 320.0, 3.3e5), PLANET_SCALE to listOf(0.01, 1.0, 8.0),
        )) for (mass in masses) {
            val shown = massAt(scale.powerOf(mass))
            assertEquals("$mass", mass, shown, 0.06 * mass)
            assertEquals("two digits are enough for $shown", shown, "%.1e".format(java.util.Locale.US, shown).toDouble(), 1e-9 * shown)
            assertEquals("and stays there", shown, massAt(scale.powerOf(shown)), 1e-6 * shown)
        }
        assertEquals(1.0, massAt(STAR_SCALE.powerOf(1.0)), 0.0)
        assertEquals(1e5, massAt(HOLE_SCALE.powerOf(1e5)), 0.0)
    }

    @Test fun `planets and stars each come back as they were left`() {
        fun SimUiState.pick(kind: Kind) = lastOf(kind).let { copy(sandbox = kind == Kind.SANDBOX).withCrash(it) }
        val mine = ImpactParams(angleDeg = 20f, velocity = 1.3f)
        val stars = SimUiState().withCrash(mine).pick(Kind.STARS)
        assertEquals("the first time the first one of the list", SCENES[0].params, stars.params)
        val shaved = stars.withCrash(SCENES[1].params)
        assertEquals(mine, shaved.pick(Kind.PLANETS).params)
        assertEquals(SCENES[1].params, shaved.pick(Kind.PLANETS).pick(Kind.STARS).params)
        assertEquals("what is there already stays", shaved.params, shaved.lastOf(Kind.STARS))
        assertEquals("the night lab goes on with planets", mine, shaved.labWorld)
        val sandbox = shaved.pick(Kind.SANDBOX)
        assertEquals(SANDBOXES[0].params, sandbox.params)
        assertEquals("all of them stay", listOf(mine, SCENES[1].params, GALAXIES[0].params, SANDBOXES[0].params), Kind.entries.map { sandbox.pick(it).params })
    }

    @Test fun `seed, particles and engine stay the user's own from one kind to the other`() {
        val usual = ImpactParams(seed = 99, particles = 20_000, shockEngine = true)
        val there = SimUiState().withCrash(usual).run { withCrash(lastOf(Kind.STARS)) }
        assertEquals(listOf(99L, 20_000, true), there.params.run { listOf(seed, particles, shockEngine) })
        val back = there.withCrash(there.params.copy(seed = 5)).run { withCrash(lastOf(Kind.PLANETS)) }
        assertEquals(usual.copy(seed = 5), back.params)
    }

    @Test fun `how fast stars meet is not said of planets or galaxies, nor the other way around`() {
        val stars = SimUiState(params = SCENES[0].params, preview = ApproachPreview(impactSpeedKms = 222_932f))
        val planets = SimUiState(params = PRESETS[0].params, preview = ApproachPreview(impactSpeedKms = 9.5f))
        val galaxies = SimUiState(params = GALAXIES[0].params, preview = ApproachPreview(impactSpeedKms = 640f))
        val all = listOf(stars, planets, galaxies)
        for (one in all) for (other in all) if (one != other) assertEquals(ApproachPreview(), one.withCrash(other.params).preview)
        assertEquals("a slider keeps its number", stars.preview, stars.withCrash(SCENES[1].params).preview)
    }

    @Test fun `a scene set up by hand is there again after trying a ready-made one`() {
        val own = ImpactParams(bodies = Pass(5e5f, BodyType.STAR, 2f, 0.4f, 0.8f).bodies())
        val state = SimUiState().withCrash(own).withCrash(SCENES[3].params).withCrash(PRESETS[1].params)
        assertEquals("and does not take the place of a crash of planets", mapOf(Kind.STARS to own), state.own)
    }

    @Test fun `a scene of two goes into the sandbox and grows there, and the one with sliders is still there`() {
        val pass = ImpactParams(bodies = Pass(5e5f, BodyType.STAR, 2f, 0.4f, 0.8f).bodies())
        val sliders = SimUiState().withCrash(pass)
        assertEquals(Kind.STARS, sliders.kind)
        val taken = sliders.copy(sandbox = true).withCrash(pass)
        assertEquals("the same two bodies", Kind.SANDBOX to pass, taken.run { kind to params })
        val grown = taken.withCrash(pass.copy(bodies = pass.bodies + star))
        assertEquals(mapOf(Kind.STARS to pass, Kind.SANDBOX to grown.params), grown.own)
        assertEquals(pass, grown.lastOf(Kind.STARS))
    }

    @Test fun `what two sliders cannot tell belongs into the sandbox`() {
        val planet = PlacedBody(BodyType.PLANET, 1f, x = 200f)
        for ((bodies, kind) in listOf(
            emptyList<PlacedBody>() to Kind.PLANETS, listOf(hole, star) to Kind.STARS, listOf(star, hole) to Kind.STARS, listOf(hole, planet) to Kind.STARS,
            listOf(star, star.copy(x = 9f)) to Kind.STARS, listOf(planet, planet.copy(x = 9f)) to Kind.STARS, listOf(star, planet) to Kind.SANDBOX,
            listOf(hole, hole.copy(x = 900f)) to Kind.SANDBOX, listOf(star) to Kind.SANDBOX, listOf(hole, star, planet) to Kind.SANDBOX,
        )) {
            assertEquals("$bodies", kind, SimUiState(params = ImpactParams(bodies = bodies)).kind)
            assertEquals("$bodies", kind == Kind.STARS, (Pass.of(bodies) ?: Encounter.of(bodies)) != null)
        }
        for (scene in SCENES) assertEquals(scene.name, Kind.STARS, SimUiState().withCrash(scene.params).kind)
        for (scene in SANDBOXES) assertEquals(scene.name, Kind.SANDBOX, SimUiState(sandbox = true).withCrash(scene.params).kind)
    }

    @Test fun `scenes are the same if nobody could tell them apart`() {
        val bodies = SCENES[0].params.bodies
        assertTrue(bodies.sameAs(bodies.map { it.copy(x = it.x * 1.0005f) }))
        assertTrue("it is the same start, whoever was told what", bodies.sameAs(bodies.map { it.copy(told = 7) }))
        assertFalse(bodies.sameAs(bodies.map { it.copy(x = it.x * 1.01f) }))
        assertFalse(bodies.sameAs(bodies.map { it.copy(mass = it.mass * 1.01f) }))
        assertFalse(bodies.sameAs(bodies.dropLast(1)))
    }
}
