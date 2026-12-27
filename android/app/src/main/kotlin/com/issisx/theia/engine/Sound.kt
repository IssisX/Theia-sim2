package com.issisx.theia.engine

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import android.os.Process
import android.os.SystemClock
import kotlin.concurrent.thread
import kotlin.math.abs

/**
 * Plays what [Thunder] makes of the run on screen, over whatever other apps play, at the volume of media. If the phone
 * does not let it, the app is silent and all else stays the same.
 */
internal class Sound {
    private val thunder = Thunder(RATE)
    private var hours = -1.0
    private var movedAt = 0L

    @Volatile private var moving = false
    private var player: Thread? = null  // guarded by this

    /**
     * Call on every frame of a run or a replay with the shown moment and the force of the shock fronts. When time stands
     * still in the middle of it, as on a phone that is too hot to go on, there is nothing to hear.
     */
    fun follow(hours: Double, force: Float) {
        val now = SystemClock.uptimeMillis()
        if (abs(hours - this.hours) > MOVES) {
            this.hours = hours
            movedAt = now
        }
        thunder.force = force
        if (now - movedAt > STILL) rest()
        else if (!moving) synchronized(this) {
            moving = true
            if (player == null) player = thread(name = "theia-sound") { play() }
        }
    }

    fun hit(strength: Float) = thunder.hit(strength)

    /** Time stopped or the app went away. What is still to be heard fades in a tenth of a second. */
    fun rest() {
        moving = false
        thunder.drop()
    }

    private fun play() {
        Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO)
        try {
            val track = open()
            try {
                track.play()
                val block = FloatArray(2 * BLOCK)
                while (true) {
                    val sounds = thunder.render(block, BLOCK, moving)
                    if (track.write(block, 0, block.size, AudioTrack.WRITE_BLOCKING) < 0) break
                    if (!sounds && !moving && over()) return
                }
            } finally {
                track.release()
            }
        } catch (e: RuntimeException) {  // each of the calls has its own
            NativeEngine.note("no sound: $e")
        }
        synchronized(this) { player = null }  // the next run tries again
    }

    private fun over(): Boolean = synchronized(this) {
        if (!moving) player = null
        !moving
    }

    private fun open(): AudioTrack {
        val least = AudioTrack.getMinBufferSize(RATE, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_FLOAT)
        return AudioTrack.Builder()
            .setAudioAttributes(
                AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build(),
            )
            .setAudioFormat(
                AudioFormat.Builder().setSampleRate(RATE).setEncoding(AudioFormat.ENCODING_PCM_FLOAT)
                    .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build(),
            )
            .setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY)
            .setBufferSizeInBytes(maxOf(2 * least, 4 * 8 * BLOCK))  // 8 bytes are a sample for both ears
            .build()
    }

    private companion object {
        const val RATE = 48_000
        const val BLOCK = RATE / 100
        const val STILL = 300L  // milliseconds without a new moment. A picture can take a while
        const val MOVES = 1e-6  // hours. Held by the heat, the clock still creeps up to the last moment there is
    }
}
