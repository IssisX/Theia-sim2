package com.issisx.theia.engine

import com.issisx.theia.engine.NativeEngine.RunFile
import com.issisx.theia.model.Filing
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class FileProblemTest {
    private val saving = Filing.Saving(1f)
    private val loading = Filing.Loading(3)

    @Test fun `there is nothing to tell when all went well`() {
        assertNull(fileProblem(saving, RunFile.OK))
        assertNull(fileProblem(loading, RunFile.OK))
    }

    @Test fun `every failure says what did not happen and why`() {
        assertEquals("Not saved: too little free storage", fileProblem(saving, RunFile.NO_ROOM))
        assertEquals("Not opened: the file of this run is damaged", fileProblem(loading, RunFile.UNREADABLE))
        assertTrue(fileProblem(saving, RunFile.FAILED)!!.startsWith("Not saved: "))
        assertTrue(fileProblem(loading, RunFile.FAILED)!!.startsWith("Not opened: "))
    }
}
