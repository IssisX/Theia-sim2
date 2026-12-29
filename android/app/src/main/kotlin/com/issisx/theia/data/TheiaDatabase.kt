package com.issisx.theia.data

import android.content.Context
import androidx.room.AutoMigration
import androidx.room.Dao
import androidx.room.Database
import androidx.room.Insert
import androidx.room.OnConflictStrategy
import androidx.room.Query
import androidx.room.Room
import androidx.room.RoomDatabase
import kotlinx.coroutines.flow.Flow

@Dao
interface ExperimentDao {
    @Query("SELECT * FROM experiments ORDER BY savedAtMillis DESC, id DESC")
    fun all(): Flow<List<ExperimentEntity>>

    @Query("SELECT id FROM experiments")
    suspend fun ids(): List<Long>

    @Query("SELECT * FROM experiments WHERE id = :id")
    suspend fun find(id: Long): ExperimentEntity?

    /** Id 0 gets a fresh id; any other id replaces that row. */
    @Insert(onConflict = OnConflictStrategy.REPLACE)
    suspend fun save(experiment: ExperimentEntity): Long

    @Query("UPDATE experiments SET name = :name WHERE id = :id")
    suspend fun rename(id: Long, name: String)

    @Query("DELETE FROM experiments WHERE id = :id")
    suspend fun delete(id: Long)
}

@Dao
interface LabCrashDao {
    @Query("SELECT * FROM lab_crashes ORDER BY id")
    fun all(): Flow<List<LabCrashEntity>>

    @Insert
    suspend fun add(crash: LabCrashEntity)
}

@Database(
    entities = [ExperimentEntity::class, LabCrashEntity::class],
    version = 7,
    autoMigrations = [
        AutoMigration(from = 1, to = 2), AutoMigration(from = 2, to = 3), AutoMigration(from = 3, to = 4), AutoMigration(from = 4, to = 5),
        AutoMigration(from = 5, to = 6), AutoMigration(from = 6, to = 7),
    ],
)
abstract class TheiaDatabase : RoomDatabase() {
    abstract fun experiments(): ExperimentDao
    abstract fun labCrashes(): LabCrashDao

    companion object {
        @Volatile private var instance: TheiaDatabase? = null

        /** One instance per process, so every observer sees every change. */
        fun get(context: Context): TheiaDatabase = instance ?: synchronized(this) {
            instance ?: Room.databaseBuilder(context.applicationContext, TheiaDatabase::class.java, "theia.db")
                .build()
                .also { instance = it }
        }
    }
}
