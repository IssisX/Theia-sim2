package com.issisx.theia.ui

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class FitRowsTest {
    private val tabs = listOf(150, 154, 160, 122)

    @Test
    fun equalWidthsWhenEveryWordFits() {
        assertEquals(listOf(listOf(200, 200, 200, 200)), fitRows(tabs, columns = 4, width = 830, space = 10))
        // The last row keeps the columns of the rows above it.
        assertEquals(listOf(listOf(200, 200), listOf(200)), fitRows(tabs.take(3), columns = 2, width = 410, space = 10))
    }

    @Test
    fun shortWordsGiveWidthToLongOnes() {
        assertEquals(listOf(listOf(155, 159, 165, 127)), fitRows(tabs, columns = 4, width = 636, space = 10))
    }

    @Test
    fun wrapsBeforeAWordIsCut() {
        assertEquals(listOf(2, 2), fitRows(tabs, columns = 4, width = 600, space = 10).map { it.size })
        assertEquals(listOf(1, 1, 1, 1), fitRows(tabs, columns = 4, width = 170, space = 10).map { it.size })
    }

    @Test
    fun neverCutsNorOverflows() {
        for (count in 1..8) for (columns in 1..8) for (width in 170..900 step 7) {
            val need = List(count) { 60 + (it * 37) % 100 }
            val rows = fitRows(need, columns, width, space = 6)
            assertEquals(count, rows.sumOf { it.size })
            for (row in rows) {
                assertTrue(row.size <= columns)
                assertTrue(row.sum() + 6 * (row.size - 1) <= width)
            }
            rows.flatten().zip(need).forEach { (given, needed) -> assertTrue(given >= needed) }
        }
        assertEquals(emptyList<List<Int>>(), fitRows(emptyList(), 4, 300, 6))
    }
}
