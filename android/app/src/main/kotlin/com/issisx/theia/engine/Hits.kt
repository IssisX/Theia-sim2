package com.issisx.theia.engine

/** Finds the hits in the engine's clock that are new since the last look, see [NativeEngine.readClock]. */
internal class Hits {
    private var seen = -1

    /** Calls [felt] with the strengths of the new ones, 1 = a usual impact, if there are any. The first look finds none. */
    fun take(clock: DoubleArray, felt: (List<Float>) -> Unit) {
        val count = clock[COUNT].toInt()
        val from = if (seen < 0) count else maxOf(seen, count - KEPT)
        seen = count
        if (from < count) felt((from until count).map { clock[COUNT + 1 + it % KEPT].toFloat() })
    }

    /** What happens until the next look is not to be felt or heard. */
    fun forget() {
        seen = -1
    }

    companion object {
        private const val COUNT = 3  // where the clock has their number. The strengths of the last ones follow
        private const val KEPT = 4
        const val CLOCK = COUNT + 1 + KEPT
    }
}
