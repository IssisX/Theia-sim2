package com.issisx.theia.engine

import android.app.Application
import android.content.Intent
import android.graphics.Bitmap
import android.net.Uri
import android.os.SystemClock
import com.issisx.theia.model.AlbumState
import com.issisx.theia.model.EventKind
import com.issisx.theia.model.Filing
import com.issisx.theia.model.LabState
import com.issisx.theia.model.RunMode
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.Telemetry
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.time.LocalDateTime
import java.time.LocalTime
import java.time.format.DateTimeFormatter
import java.util.Locale
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/*
 * One file that shows how the app does on this phone: the report and what was on the screen. The user picks its place
 * once, for example in their Google Drive, and from then on the app replaces it by itself. Whoever helps with the app and
 * can read that place sees what the user sees, without anything being passed along.
 */

private const val READ_WRITE = Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION
private const val LOOK_EVERY = 15_000L  // ms
private const val WRITE_EVERY = 120_000L

/**
 * Held while the file is open. A place is only let go of when nothing writes there any more. One for the whole process:
 * a simulator that was closed may still be writing when the next one opens.
 */
private val writing = Mutex()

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

/** What the user has set and what is shown, without the numbers that change by themselves all the time. */
private fun SimUiState.settings() =
    copy(telemetry = Telemetry(), experiments = emptyList(), shockCurve = emptyList(), lab = LabState(), album = AlbumState())

internal class Picture(val page: Page, val name: String, val jpeg: ByteArray)

/** The latest of each kind, so that the planets before the hit stay in however long a run goes on. */
internal fun List<Picture>.with(new: Picture): List<Picture> {
    if (lastOrNull()?.jpeg.contentEquals(new.jpeg)) return this  // nothing has changed since
    val same = count { it.page == new.page }
    val oldest = if (same >= new.page.most) first { it.page == new.page } else null
    return this - setOfNotNull(oldest) + new
}

internal fun zip(texts: Map<String, String>, pictures: List<Picture>): ByteArray {
    val bytes = ByteArrayOutputStream()
    ZipOutputStream(bytes).use { zip ->
        for ((name, content) in texts.mapValues { it.value.encodeToByteArray() } + pictures.associate { it.name to it.jpeg }) {
            zip.putNextEntry(ZipEntry(name))
            zip.write(content)
            zip.closeEntry()
        }
    }
    return bytes.toByteArray()
}

/** Main thread only, except for what a write does with what it was given. */
internal class Album(private val app: Application) {
    /** Where the file is, null when switched off. Android keeps that for the app, until it is installed anew. */
    private var place: Uri? = app.contentResolver.persistedUriPermissions.firstOrNull { it.isWritePermission }?.uri
    private val now = MutableStateFlow(AlbumState(on = place != null))
    val state: StateFlow<AlbumState> = now.asStateFlow()

    /** Counts how often [place] was picked or given up. What was begun before that does not count after it. */
    private var change = 0

    private var pictures = emptyList<Picture>()
    private var held: List<Any>? = null  // what the file at [place] holds, null before it was written to its end
    private var due = 0L
    private var took = 0L

    /** The user has picked a place. */
    suspend fun moveTo(new: Uri) {
        val refused = runCatching { app.contentResolver.takePersistableUriPermission(new, READ_WRITE) }.exceptionOrNull()
        if (app.contentResolver.persistedUriPermissions.none { it.uri == new && it.isWritePermission }) {
            NativeEngine.note("Album: no lasting access, ${refused ?: "nothing said"}")
            return now.update { it.copy(lost = true) }
        }
        change++
        place = new
        held = null
        now.value = AlbumState(on = true)
        forgetTheRest()
    }

    /** From here on nothing new is looked at or written. The file stays where it is. */
    suspend fun close() {
        change++
        place = null
        pictures = emptyList()
        now.value = AlbumState()
        forgetTheRest()
    }

    private suspend fun forgetTheRest() = withContext(NonCancellable) {
        writing.withLock {
            for (old in app.contentResolver.persistedUriPermissions)
                if (old.uri != place) app.contentResolver.releasePersistableUriPermission(old.uri, READ_WRITE)
        }
    }

    /** Runs while the app is on screen. A slow place holds up no picture. */
    suspend fun follow(state: StateFlow<SimUiState>, look: suspend () -> Bitmap?) = coroutineScope {
        if (held == null) due = SystemClock.elapsedRealtime() + 2 * LOOK_EVERY  // sooner with the first picture
        launch {
            while (true) {
                delay(2_000)
                if (SystemClock.elapsedRealtime() >= due) write(state.value)
            }
        }
        var last: Page? = null
        var lookedAt = 0L
        while (true) {
            delay(2_000)
            val page = if (place != null) pageOf(state.value) else null
            if (page != null && (page != last || SystemClock.elapsedRealtime() - lookedAt >= LOOK_EVERY)) {
                val seen = state.value
                val asked = change
                val jpeg = look()?.let { jpeg(it) }
                if (jpeg != null && asked == change) {
                    last = page
                    lookedAt = SystemClock.elapsedRealtime()
                    if (pictures.isEmpty()) due = lookedAt
                    val time = LocalTime.now().format(DateTimeFormatter.ofPattern("HHmmss"))
                    val name = String.format(Locale.US, "%s %s, %.2f h, %s.jpg", page, time, seen.telemetry.hours, seen.viewMode)
                    pictures = pictures.with(Picture(page, name, jpeg))
                }
            }
        }
    }

    private suspend fun jpeg(screen: Bitmap): ByteArray = withContext(Dispatchers.Default) {
        val bytes = ByteArrayOutputStream()
        screen.compress(Bitmap.CompressFormat.JPEG, 85, bytes)
        screen.recycle()
        bytes.toByteArray()
    }

    /**
     * Replaces the file if there is something new. Once begun it goes on to its end, even if the app is left meanwhile.
     * What could not be written stays new, and the next time tries again.
     */
    suspend fun write(seen: SimUiState) = writing.withLock {
        withContext(NonCancellable) {
            val to = place ?: return@withContext
            val asked = change
            val began = SystemClock.elapsedRealtime()
            val shown = pictures
            val before = held
            val last = took
            val result = withContext(Dispatchers.IO) {
                runCatching {
                    val settings = seen.settings()
                    val new = shown + app.notedLast() + settings
                    if (new != before) {
                        val texts = mapOf(
                            "report.txt" to app.report(),
                            "state.txt" to "Written ${LocalDateTime.now()}, the one before took $last ms\n${seen.telemetry}\n$settings",
                        )
                        replace(to, zip(texts, shown))
                    }
                    new
                }
            }
            if (asked != change) return@withContext  // it was moved or switched off meanwhile
            if (before != null && result.getOrNull() == before) return@withContext  // nothing new
            due = began + WRITE_EVERY
            result.onSuccess {
                held = it
                took = SystemClock.elapsedRealtime() - began
                now.value = AlbumState(on = true, saved = LocalTime.now().format(DateTimeFormatter.ofPattern("H:mm")))
            }.onFailure { failure ->
                held = null
                if (!now.value.lost) NativeEngine.note("Album: $failure")
                now.update { it.copy(lost = true) }
            }
        }
    }

    /** Not every place knows each of these ways to open a file for that. */
    private fun replace(place: Uri, content: ByteArray) {
        val files = app.contentResolver
        var why: Throwable? = null
        for (mode in listOf("wt", "rwt", "w")) {
            val file = runCatching { files.openOutputStream(place, mode) }.onFailure { why = why ?: it }.getOrNull() ?: continue
            file.use { it.write(content) }
            // The last one may leave the end of a longer file standing.
            if (mode == "w") check(files.openFileDescriptor(place, "r")?.use { it.statSize } == content.size.toLong()) { "the old file shows through" }
            return
        }
        throw why ?: IOException("no way to write there")
    }
}
