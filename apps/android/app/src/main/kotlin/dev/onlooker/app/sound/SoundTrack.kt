package dev.onlooker.app.sound

import dev.onlooker.app.core.Native
import dev.onlooker.app.core.OnlookerCore

/**
 * Where one source's packets go on a recording's track, so that it has no
 * holes: the core's onlooker_sound_track. From one thread at a time.
 */
class SoundTrack private constructor(private var handle: Long) : AutoCloseable {
    /**
     * Write `silence` samples of silence, then the packet without its first
     * `skip` samples; the first of all those goes at `position`, counted in
     * samples from the track's zero.
     */
    class Place(val position: Long, val silence: Int, val skip: Int)

    private val out = LongArray(3)

    /** Places one packet of `samples` samples for each channel. Null if the core refuses it. */
    fun place(timestamp: Double, samples: Int): Place? {
        if (handle == 0L || Native.soundTrackPlace(handle, timestamp, samples, out) != OnlookerCore.OK) return null
        return Place(out[0], out[1].toInt(), out[2].toInt())
    }

    override fun close() {
        if (handle != 0L) Native.soundTrackDestroy(handle)
        handle = 0
    }

    companion object {
        /**
         * `zero`: the phone-clock time of the track's first sample. `rate`:
         * of every packet that will be placed. Null if the core makes none.
         */
        fun create(zero: Double, rate: Int): SoundTrack? {
            val handle = Native.soundTrackCreate(zero, rate)
            return if (handle != 0L) SoundTrack(handle) else null
        }
    }
}
