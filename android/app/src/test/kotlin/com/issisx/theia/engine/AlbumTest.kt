package com.issisx.theia.engine

import com.issisx.theia.model.Bookmark
import com.issisx.theia.model.EventKind
import com.issisx.theia.model.Filing
import com.issisx.theia.model.LabCell
import com.issisx.theia.model.LabState
import com.issisx.theia.model.RunMode
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.Telemetry
import java.util.zip.ZipInputStream
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Test

class AlbumTest {
    private fun at(hours: Double, mode: RunMode = RunMode.RUNNING, hit: Double? = 0.7, kind: EventKind = EventKind.PEAK_IMPACT) = SimUiState(
        telemetry = Telemetry(mode = mode, hours = hours, particles = 40_000),
        bookmarks = listOfNotNull(hit?.let { Bookmark(it, kind, 1f, 14.9) }),
    )

    private fun namesIn(zip: ByteArray): Map<String, ByteArray> = ZipInputStream(zip.inputStream()).use { z ->
        generateSequence { z.nextEntry }.associate { it.name to z.readBytes() }
    }

    @Test fun `a picture belongs to the time before the hit, to the hit or to what comes later`() {
        assertEquals(Page.BEFORE, pageOf(at(0.0, RunMode.STAGED, hit = null)))
        assertEquals(Page.BEFORE, pageOf(at(0.5, hit = null)))
        assertEquals(Page.BEFORE, pageOf(at(0.5, RunMode.REPLAY)))
        assertEquals(Page.HIT, pageOf(at(0.7)))
        assertEquals(Page.HIT, pageOf(at(1.2, RunMode.PAUSED)))
        assertEquals(Page.LATER, pageOf(at(9.0)))
        for (kind in EventKind.entries) {  // a star that a black hole tears collides with nothing
            assertEquals(Page.HIT, pageOf(at(0.7, kind = kind)))
            assertEquals(Page.LATER, pageOf(at(9.0, kind = kind)))
        }
    }

    @Test fun `nothing is worth a picture without particles, while a run is loaded and in the night lab`() {
        assertNull(pageOf(SimUiState()))
        assertNull(pageOf(at(1.0).copy(filing = Filing.Loading(3))))
        assertNull(pageOf(at(1.0).copy(fatalError = "gone")))
        assertNull(pageOf(at(1.0).copy(lab = LabState(running = LabCell(0, 0)))))
    }

    @Test fun `the planets before the hit stay in, and the latest of the rest`() {
        val first = listOf<Picture>().with(Picture(Page.BEFORE, "a", byteArrayOf(1)))
        assertSame(first, first.with(Picture(Page.BEFORE, "b", byteArrayOf(1))))  // the same picture again
        var all = first.with(Picture(Page.BEFORE, "c", byteArrayOf(2)))
        for (i in 3..9) all = all.with(Picture(Page.LATER, "later $i", byteArrayOf(i.toByte())))
        assertEquals(listOf("a"), first.map { it.name })  // a write that is under way keeps what it was given
        val inside = namesIn(zip(mapOf("report.txt" to "All is well"), all))
        assertEquals(listOf("report.txt", "c", "later 8", "later 9"), inside.keys.toList())
        assertEquals("All is well", inside.getValue("report.txt").decodeToString())
        assertArrayEquals(byteArrayOf(9), inside["later 9"])
    }
}
