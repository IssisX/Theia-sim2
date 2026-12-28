package com.issisx.theia.engine

import android.app.ActivityManager
import android.app.Application
import android.app.ApplicationExitInfo
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.BatteryManager
import android.os.Build
import android.os.PowerManager
import java.io.File
import java.util.Date
import java.util.Locale

/*
 * What the app notes about itself while it is used: runs and their speed, heat, how it was left and why it ended. It
 * stays on the phone, in a file that never grows large, until someone taps "Copy report" or lets the app keep an album.
 */

private val Context.notes get() = File(noBackupFilesDir, "notes.txt")

/** Changes with every line that is noted. */
internal fun Context.notedLast(): Any = notes.lastModified() to notes.length()

private val Context.version: String
    get() = packageManager.getPackageInfo(packageName, 0).run { "version $versionName, installed ${Date(lastUpdateTime)}" }

/** How the app ended the last times, latest first. */
private fun Context.ends(most: Int): List<ApplicationExitInfo> =
    getSystemService(ActivityManager::class.java).getHistoricalProcessExitReasons(null, 0, most)

/** Call first thing in every process of the app. Returns how the one before ended, as far as Android knows. */
internal fun Application.beginNotes(): ApplicationExitInfo? {
    NativeEngine.keepNotes(notes.path)
    NativeEngine.note("The app starts, $version")
    val last = ends(1).firstOrNull()
    if (last != null) {
        NativeEngine.note("Before that it ended: ${last.toString().substringAfter('(')}")
        traceOf(last)?.lineSequence()?.forEach(NativeEngine::note)
    }
    val before = Thread.getDefaultUncaughtExceptionHandler()
    Thread.setDefaultUncaughtExceptionHandler { thread, e ->
        e.stackTraceToString().lineSequence().take(40).forEach(NativeEngine::note)
        before?.uncaughtException(thread, e)
    }
    return last
}

/** How warm the battery is and how much it gives, and how near the phone is to slowing down (at 1). */
internal fun Context.heat(): String {
    val battery = registerReceiver(null, IntentFilter(Intent.ACTION_BATTERY_CHANGED))
    val degrees = (battery?.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0) ?: 0) / 10.0
    val charge = battery?.getIntExtra(BatteryManager.EXTRA_LEVEL, 0) ?: 0
    val plugged = (battery?.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) ?: 0) != 0
    val flow = getSystemService(BatteryManager::class.java).getIntProperty(BatteryManager.BATTERY_PROPERTY_CURRENT_NOW)
    val headroom = getSystemService(PowerManager::class.java).getThermalHeadroom(0)
    return String.format(
        Locale.US, "Battery %.1f degrees, %d %%, current %d%s, heat at %.2f of the limit",
        degrees, charge, flow, if (plugged) ", plugged in" else "", headroom,
    )
}

/** The latest notes and what else tells how the app fares on this phone, short enough for the clipboard and a message. */
internal fun Context.report(): String = buildString {
    appendLine("Theia Impact 3D, $version")
    appendLine("${Build.MANUFACTURER} ${Build.MODEL}, Android ${Build.VERSION.RELEASE}, ${Build.DISPLAY}")
    appendLine(heat())
    appendLine("\nHow it ended before, latest first:")
    for (end in ends(10)) appendLine(end.toString().substringAfter('(').take(400))
    appendLine("\nNotes:")
    val lines = listOf(File(notes.path + ".old"), notes).filter { it.exists() }.flatMap { it.readLines() }
    var room = 40_000
    append(lines.takeLastWhile { line -> room -= line.length + 1; room > 0 }.joinToString("\n"))
}

/** Where the app was when it crashed in native code or no longer answered, null when it ended in another way. */
private fun traceOf(end: ApplicationExitInfo): String? = try {
    when (end.reason) {
        ApplicationExitInfo.REASON_CRASH_NATIVE -> end.traceInputStream?.use { crashIn(Message(it.readBytes())) }
        ApplicationExitInfo.REASON_ANR -> end.traceInputStream?.use { waitingIn(it.readBytes().decodeToString()) }
        else -> null
    }
} catch (e: Exception) {
    "not readable: $e"
}

/** The calls of the two threads that can keep the app from answering. */
private fun waitingIn(text: String) = listOf("main", "theia-render").joinToString("\n\n") { name ->
    name + text.substringAfter("\n\"$name\"", " is not there").lineSequence().takeWhile { it.isNotBlank() }.take(40).joinToString("\n")
}

/** The signal and the calls of the thread that crashed; the numbers are those of Android's tombstone.proto. */
private fun crashIn(tombstone: Message): String {
    val signal = tombstone.messages(10).first()
    val thread = tombstone.messages(16).first { it.number(1) == tombstone.number(6) }.messages(2).first()
    val calls = thread.messages(4).take(40).map { "  ${it.text(6).substringAfterLast('/')} ${it.number(1).toString(16)} ${it.text(4)}" }
    return (listOf("${signal.text(2)} ${signal.text(4)} in ${thread.text(2)} ${tombstone.text(14)}") + calls).joinToString("\n")
}

/** A message in the Protocol Buffers format, read by the numbers of its fields. */
private class Message(bytes: ByteArray) {
    private val numbers = HashMap<Int, Long>()
    private val parts = HashMap<Int, MutableList<ByteArray>>()

    init {
        var at = 0
        fun number(): Long {
            var value = 0L
            var shift = 0
            do {
                val next = bytes[at++].toInt()
                value = value or ((next and 0x7f).toLong() shl shift)
                shift += 7
            } while (next < 0)
            return value
        }
        while (at < bytes.size) {
            val key = number().toInt()
            when (key and 7) {
                0 -> numbers[key shr 3] = number()
                1 -> at += 8
                2 -> {
                    val size = number().toInt()
                    parts.getOrPut(key shr 3) { ArrayList() } += bytes.copyOfRange(at, at + size)
                    at += size
                }
                5 -> at += 4
            }
        }
    }

    fun number(field: Int) = numbers[field] ?: 0
    fun text(field: Int) = parts[field]?.last()?.decodeToString().orEmpty()
    fun messages(field: Int) = parts[field].orEmpty().map(::Message)
}
