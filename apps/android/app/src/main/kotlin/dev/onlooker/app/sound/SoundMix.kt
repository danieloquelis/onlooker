package dev.onlooker.app.sound

import dev.onlooker.app.core.Native

/**
 * Several sources of sound added together on one track: the core's
 * onlooker_sound_mix. Each source is a stream without holes from the
 * track's zero, at the track's rate. From one thread at a time.
 */
class SoundMix private constructor(private var handle: Long) : AutoCloseable {
    /**
     * The next `frames` samples of source number `source` (from 0), with
     * `channels` (1 or 2) taking turns. Returns how many were left out
     * because their stretch was finished already; -1 if the core refuses.
     */
    fun add(source: Int, samples: ShortArray, frames: Int, channels: Int): Int =
        if (handle == 0L) -1 else Native.soundMixAdd(handle, source, samples, frames, channels)

    /**
     * Moves up to `capacity` finished samples for each channel to `out`,
     * and where the first goes to `position[0]`. `all`: everything brought
     * so far is finished. Returns how many were moved; 0 if none is
     * finished, -1 if the core refuses.
     */
    fun take(all: Boolean, out: ShortArray, capacity: Int, position: LongArray): Int =
        if (handle == 0L) -1 else Native.soundMixTake(handle, all, out, capacity, position)

    override fun close() {
        if (handle != 0L) Native.soundMixDestroy(handle)
        handle = 0
    }

    companion object {
        /** A mix at `rate` with `channels` (1 or 2) for `sources` sources. Null if the core makes none. */
        fun create(rate: Int, channels: Int, sources: Int): SoundMix? {
            val handle = Native.soundMixCreate(rate, channels, sources)
            return if (handle != 0L) SoundMix(handle) else null
        }
    }
}
