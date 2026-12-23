package com.issisx.theia.data

import android.content.Context
import com.issisx.theia.model.Experiment
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.map

/** The saved runs. */
class ExperimentRepository(context: Context) {
    private val dao = TheiaDatabase.get(context).experiments()

    /** Newest first. */
    val experiments: Flow<List<Experiment>> = dao.all().map { rows -> rows.map { it.toModel() } }

    /** Inserts when the id is 0, otherwise replaces that run. Returns the id. */
    suspend fun save(experiment: Experiment): Long = dao.save(experiment.toEntity())

    suspend fun find(id: Long): Experiment? = dao.find(id)?.toModel()

    suspend fun rename(id: Long, name: String) = dao.rename(id, name)

    suspend fun delete(id: Long) = dao.delete(id)
}
