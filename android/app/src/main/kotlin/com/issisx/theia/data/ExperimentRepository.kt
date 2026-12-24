package com.issisx.theia.data

import android.content.Context
import androidx.room.withTransaction
import com.issisx.theia.model.Experiment
import java.io.File
import java.io.IOException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.flowOn
import kotlinx.coroutines.flow.map

/** The saved runs: a row in the database says what each one is, and a file written by the engine holds the run itself. */
class ExperimentRepository(context: Context) {
    private val database = TheiaDatabase.get(context)
    private val dao = database.experiments()

    /** Stays on the phone: a run can take gigabytes, far too much for a cloud backup. */
    private val folder = File(context.noBackupFilesDir, "runs")

    /** Newest first. */
    val experiments: Flow<List<Experiment>> =
        dao.all().map { rows -> rows.map { it.toModel(file(it.id).length()) } }.flowOn(Dispatchers.IO)

    /** The file of a saved run. Ids are never used twice, so a file cannot end up with another run. */
    fun file(id: Long) = File(folder, "$id.run")

    /** The run that was on screen and not saved when the app was left or closed. */
    private val kept = File(folder, "kept.run")

    /** Its name from [takeKept] to [putKeptBack]. */
    private val tried = File(folder, "kept.try")

    fun keep(draft: File): Boolean = draft.renameTo(kept)

    /**
     * The kept run for opening it, or null when there is none. Should that ever crash the app, the next start does
     * without: until [putKeptBack] nobody finds it again.
     */
    fun takeKept(): File? = tried.takeIf { kept.renameTo(it) }

    fun putKeptBack() {
        tried.renameTo(kept)
    }

    fun dropKept() {
        kept.delete()
        tried.delete()
    }

    /** Where a run is written to until it is complete. */
    fun draft(): File {
        folder.mkdirs()
        return File(folder, "new.part")
    }

    /** Adds a run whose file is complete: both are there afterwards, or neither. Returns its id. */
    suspend fun add(experiment: Experiment, draft: File): Long = try {
        database.withTransaction {
            val id = dao.save(experiment.toEntity())
            if (!draft.renameTo(file(id))) throw IOException("Could not name ${draft.path}")
            id
        }
    } finally {
        draft.delete()  // still there only when that failed
    }

    suspend fun rename(id: Long, name: String) = dao.rename(id, name)

    /** The file goes first: a full phone has no room for any change to the database before that. */
    suspend fun delete(id: Long) {
        file(id).delete()
        dao.delete(id)
    }

    /** Removes files that belong to no run, left behind when the app was ended in the middle of something. */
    suspend fun tidy(but: File?) {
        val found = folder.listFiles().orEmpty()
        val known = dao.ids().map { file(it) }
        for (f in found) if (f !in known && f != but) f.delete()
    }
}
