package com.issisx.theia.engine

import android.app.Application
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.net.Uri
import android.os.SystemClock
import com.issisx.theia.model.AlbumState
import com.issisx.theia.model.EventKind
import com.issisx.theia.model.Filing
import com.issisx.theia.model.RunMode
import com.issisx.theia.model.SimUiState
import java.io.ByteArrayOutputStream
import java.time.LocalTime
import java.time.format.DateTimeFormatter
import java.util.Locale
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/*
 * One file that shows how the app does on this phone: the report and what was on the screen. The user picks its place
 * once, for example in their Google Drive, and from then on the app replaces it by itself. Whoever helps with the app and
 * can read that place sees what the user sees, without anything being passed along.
 */

private const val READ_WRITE = Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION

/** Where the file is. Android keeps that for the app; on another phone and after a new installation there is none. */
private val Context.place: Uri?
    get() = contentResolver.persistedUriPermissions.firstOrNull { it.isWritePermission }?.uri

/** What a picture shows, and how many of the latest ones are kept. */
internal enum class Page(val most: Int) { BEFORE(1), HIT(2), LATER(2) }

/** Null while there is nothing worth a picture. */
internal fun pageOf(state: SimUiState): Page? {
    val t = state.telemetry
    if (t.particles == 0 || state.fatalError != null || state.filing is Filing.Loading || state.lab.running != null) return null
    val hit = state.bookmarks.firstOrNull { it.kind == EventKind.PEAK_IMPACT }
    return when {
        t.mode == RunMode.STAGED || hit == null || t.hours < hit.hours -> Page.BEFORE
        t.hours < hit.hours + 0.6 -> Page.HIT
        else -> Page.LATER
    }
}

/** The latest pictures of each kind, so that the planets before the hit stay in however long a run goes on. */
internal class Pages {
    private class Picture(val page: Page, val name: String, val jpeg: ByteArray)

    private val all = ArrayList<Picture>()

    /** False when nothing has changed since the last one. */
    fun add(page: Page, name: String, jpeg: ByteArray): Boolean {
        if (all.lastOrNull()?.jpeg.contentEquals(jpeg)) return false
        all += Picture(page, name, jpeg)
        if (all.count { it.page == page } > page.most) all.remove(all.first { it.page == page })
        return true
    }

    fun zip(texts: Map<String, String>): ByteArray {
        val bytes = ByteArrayOutputStream()
        ZipOutputStream(bytes).use { zip ->
            for ((name, content) in texts.mapValues { it.value.encodeToByteArray() } + all.associate { it.name to it.jpeg }) {
                zip.putNextEntry(ZipEntry(name))
                zip.write(content)
                zip.closeEntry()
            }
        }
        return bytes.toByteArray()
    }
}

/** Main thread only. */
internal class Album(private val app: Application) {
    private val now = MutableStateFlow(AlbumState(on = app.place != null))
    val state: StateFlow<AlbumState> = now.asStateFlow()

    private val pages = Pages()
    private val writing = Mutex()
    private var news = false  // since the file was written
    private var writtenAt = 0L

    /** The user has picked a place, or none. */
    fun moveTo(place: Uri?) {
        if (place == null) return
        val kept = runCatching { app.contentResolver.takePersistableUriPermission(place, READ_WRITE) }
        kept.exceptionOrNull()?.let { NativeEngine.note("Album: $it") } ?: forgetAllBut(place)
        now.value = AlbumState(on = app.place != null, lost = kept.isFailure)
        news = true
    }

    /** No more writing. The file stays where it is. */
    fun close() {
        forgetAllBut(null)
        now.value = AlbumState()
    }

    private fun forgetAllBut(place: Uri?) = app.contentResolver.run {
        for (old in persistedUriPermissions) if (old.uri != place) releasePersistableUriPermission(old.uri, READ_WRITE)
    }

    /** Runs while the app is on screen. A picture that shows nothing new costs nothing but the look. */
    suspend fun follow(state: StateFlow<SimUiState>, look: suspend () -> Bitmap?) {
        var last: Page? = null
        var takenAt = 0L
        while (true) {
            delay(2_000)
            val page = if (now.value.on) pageOf(state.value) else null
            if (page == null || page == last && SystemClock.elapsedRealtime() - takenAt < 15_000) continue
            val screen = look() ?: continue
            last = page
            takenAt = SystemClock.elapsedRealtime()
            val seen = state.value
            val name = String.format(
                Locale.US, "%s %s, %.2f h, %s.jpg", page, LocalTime.now().format(DateTimeFormatter.ofPattern("HHmmss")),
                seen.telemetry.hours, seen.viewMode,
            )
            val jpeg = withContext(Dispatchers.Default) {
                ByteArrayOutputStream().also { screen.compress(Bitmap.CompressFormat.JPEG, 85, it) }.toByteArray()
            }
            screen.recycle()
            if (pages.add(page, name, jpeg)) news = true
            if (writtenAt == 0L || SystemClock.elapsedRealtime() - writtenAt > 120_000) write(seen)
        }
    }

    /** Replaces the file if there is something new. */
    suspend fun write(seen: SimUiState) = writing.withLock {
        val place = app.place
        if (place == null || !news && seen.fatalError == null) return@withLock
        news = false
        val began = SystemClock.elapsedRealtime()
        val failure = withContext(Dispatchers.IO) {
            runCatching {
                val what = seen.copy(experiments = emptyList(), shockCurve = emptyList()).toString()
                val zip = pages.zip(mapOf("report.txt" to app.report(), "state.txt" to what))
                app.contentResolver.openOutputStream(place, "wt")!!.use { it.write(zip) }
            }.exceptionOrNull()
        }
        writtenAt = SystemClock.elapsedRealtime()
        NativeEngine.note("Album: ${failure ?: "written"} after ${writtenAt - began} ms")
        now.update {
            if (failure != null) it.copy(lost = true)
            else it.copy(saved = LocalTime.now().format(DateTimeFormatter.ofPattern("H:mm")), lost = false)
        }
    }
}
