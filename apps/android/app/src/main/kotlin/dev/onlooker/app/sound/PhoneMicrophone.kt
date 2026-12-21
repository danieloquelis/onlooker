package dev.onlooker.app.sound

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.PackageManager
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.AudioTimestamp
import android.media.MediaRecorder
import android.os.Process
import android.util.Log
import dev.onlooker.app.tracking.PhoneClock
import java.util.concurrent.atomic.AtomicLong

/**
 * The phone's own microphone, for voices and the room (DESIGN.md, "Sound").
 * It listens with an AudioRecord on a thread of its own, apart from the
 * camera and its tracking.
 *
 * Each block goes to `onBlock`, on that thread: the phone-clock time of its
 * first sample, the rate and channels the recorder really has, and `frames`
 * samples for each channel, 16 bits, the channels taking turns. The array
 * is used again for the next block, so copy what is kept.
 *
 * A block's time is the system's own for its first sample
 * (AudioRecord.getTimestamp), brought from the time since boot to the
 * phone's clock. How long the microphone and the system take before that
 * (the input latency) is not taken off; the iPhone app does not either.
 */
class PhoneMicrophone(
    context: Context,
    private val onBlock: (timestamp: Double, rate: Int, channels: Int, samples: ShortArray, frames: Int) -> Unit,
) {
    private val context = context.applicationContext
    private val lock = Any()
    @Volatile private var record: AudioRecord? = null
    private var thread: Thread? = null
    @Volatile private var running = false

    /**
     * Blocks whose time the system did not give. They are stamped with the
     * moment they were read, less their own length.
     */
    val blocksWithoutSystemTime = AtomicLong()

    /** Blocks handed on since the first start. */
    val blocks = AtomicLong()

    val listening: Boolean get() = running

    /**
     * Starts listening. False if the person has not allowed the microphone
     * or the phone gives no recorder. True if it listens already.
     */
    fun start(): Boolean = synchronized(lock) {
        if (thread != null) return true
        if (context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED) {
            return false
        }
        val made = open(AudioFormat.CHANNEL_IN_STEREO) ?: open(AudioFormat.CHANNEL_IN_MONO)
        if (made == null) {
            Log.w(TAG, "the phone gives no recorder for the microphone")
            return false
        }
        try {
            made.startRecording()
        } catch (e: Exception) {
            Log.w(TAG, "the microphone does not start", e)
        }
        if (made.recordingState != AudioRecord.RECORDSTATE_RECORDING) {
            made.release()
            return false
        }
        record = made
        running = true
        thread = Thread({ listen(made) }, "onlooker-microphone").apply { start() }
        true
    }

    /** Stops listening. Back only once the last block has been handed on, unless called from `onBlock`. */
    fun stop() {
        val (made, worker) = synchronized(lock) {
            val pair = record to thread
            record = null
            thread = null
            running = false
            pair
        }
        // Stopping the recorder ends the read the thread waits in.
        try {
            made?.stop()
        } catch (e: Exception) {
            Log.w(TAG, "the microphone does not stop cleanly", e)
        }
        if (worker != null && worker !== Thread.currentThread()) {
            try {
                worker.join()
            } catch (e: InterruptedException) {
                Thread.currentThread().interrupt()
            }
        }
    }

    /** A recorder with these channels, or null if the phone has none. */
    @SuppressLint("MissingPermission")
    private fun open(channelMask: Int): AudioRecord? {
        try {
            val least = AudioRecord.getMinBufferSize(RATE_ASKED, channelMask, AudioFormat.ENCODING_PCM_16BIT)
            if (least <= 0) return null
            val channels = if (channelMask == AudioFormat.CHANNEL_IN_STEREO) 2 else 1
            val wanted = RATE_ASKED / BLOCKS_A_SECOND * channels * BYTES_A_SAMPLE * BLOCKS_OF_ROOM
            val made = AudioRecord(
                MediaRecorder.AudioSource.CAMCORDER, RATE_ASKED, channelMask, AudioFormat.ENCODING_PCM_16BIT,
                maxOf(least, wanted),
            )
            if (made.state == AudioRecord.STATE_INITIALIZED) return made
            made.release()
        } catch (e: Exception) {
            Log.w(TAG, "no recorder for channel mask $channelMask", e)
        }
        return null
    }

    /** The thread's work: reads block after block until the recorder is stopped. Releases it at the end. */
    private fun listen(made: AudioRecord) {
        try {
            Process.setThreadPriority(Process.THREAD_PRIORITY_AUDIO)
            // What the recorder really has, which need not be what was asked for.
            val rate = made.sampleRate
            val channels = made.channelCount
            if (rate < 1 || channels < 1) return
            val block = maxOf(rate / BLOCKS_A_SECOND, 1)
            val samples = ShortArray(block * channels)
            val stamp = AudioTimestamp()
            // Samples for each channel read before the block in hand.
            var read = 0L
            while (record === made) {
                val got = made.read(samples, 0, samples.size, AudioRecord.READ_BLOCKING)
                if (got <= 0) break
                val readAt = PhoneClock.now()
                val frames = got / channels
                if (frames == 0) continue
                val time = if (made.getTimestamp(stamp, AudioTimestamp.TIMEBASE_BOOTTIME) == AudioRecord.SUCCESS) {
                    // The system says when one sample was heard; the block's
                    // first is so many samples before or after it.
                    PhoneClock.of(stamp.nanoTime) + (read - stamp.framePosition).toDouble() / rate
                } else {
                    blocksWithoutSystemTime.incrementAndGet()
                    readAt - frames.toDouble() / rate
                }
                read += frames
                blocks.incrementAndGet()
                if (record === made) onBlock(time, rate, channels, samples, frames)
            }
        } catch (e: Exception) {
            Log.w(TAG, "the microphone stopped", e)
        } finally {
            synchronized(lock) {
                if (record === made) {
                    record = null
                    thread = null
                    running = false
                }
            }
            try {
                made.release()
            } catch (e: Exception) {
                Log.w(TAG, "the recorder was not released", e)
            }
        }
    }

    private companion object {
        const val TAG = "onlooker-microphone"

        /**
         * The rate asked for, samples a second: Android's usual one, which
         * every phone records at. The rate handed on is read back from the
         * recorder, not taken from here.
         */
        const val RATE_ASKED = 48_000

        /** A block is a fiftieth of a second, as the iPhone app asks its engine for. Chosen. */
        const val BLOCKS_A_SECOND = 50

        /** The recorder holds at least this many blocks, so a read that comes late loses nothing. Chosen. */
        const val BLOCKS_OF_ROOM = 8

        /** 16 bits. */
        const val BYTES_A_SAMPLE = 2
    }
}
