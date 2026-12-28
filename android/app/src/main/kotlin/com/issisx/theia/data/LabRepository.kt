package com.issisx.theia.data

import android.content.Context
import androidx.room.ColumnInfo
import androidx.room.Embedded
import androidx.room.Entity
import androidx.room.PrimaryKey
import com.issisx.theia.model.Fate
import com.issisx.theia.model.LabCrash
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.flowOn
import kotlinx.coroutines.flow.map

/** One crash of the night lab as stored on disk. Changing a column needs a new database version and a migration. */
@Entity(tableName = "lab_crashes")
data class LabCrashEntity(
    @PrimaryKey(autoGenerate = true) val id: Long,
    @Embedded(prefix = "param_") val params: ParamColumns,
    val hours: Double,
    val seconds: Double,
    @Embedded(prefix = "out_") val outcome: OutcomeColumns,
    /** Ordinal of [Fate]. */
    val fate: Int,
    @ColumnInfo(defaultValue = "0") val realRock: Boolean,
)

internal fun LabCrash.toEntity() =
    LabCrashEntity(0, params.toColumns(), hours, seconds, outcome.toColumns(), fate.ordinal, params.realRock)

internal fun LabCrashEntity.toModel() = LabCrash(
    params.toModel(realRock = realRock), hours, seconds, outcome.toModel(), Fate.entries.getOrElse(fate) { Fate.BROKEN },
)

/** What the night lab has found, for good. */
class LabRepository(context: Context) {
    private val dao = TheiaDatabase.get(context).labCrashes()

    /** Oldest first. */
    val crashes: Flow<List<LabCrash>> = dao.all().map { rows -> rows.map { it.toModel() } }.flowOn(Dispatchers.IO)

    suspend fun add(crash: LabCrash) {
        dao.add(crash.toEntity())
    }
}
