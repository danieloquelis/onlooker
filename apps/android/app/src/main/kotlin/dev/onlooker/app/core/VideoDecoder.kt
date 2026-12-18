package dev.onlooker.app.core

import java.nio.ByteBuffer

/**
 * The core's video decoder (onlooker_decoder). PhoneLink.decodeNextVideo
 * feeds it; decoded frames wait here, a few at most, the oldest dropped
 * first. One thread at a time. Call close when done.
 */
class VideoDecoder : AutoCloseable {
    internal var handle: Long = Native.decoderCreate()
        private set

    init {
        check(handle != 0L) { "no video decoder on this device" }
    }

    class Stats(n: LongArray) {
        val packets = n[0]
        val decoded = n[1]
        val failed = n[2]
        val dropped = n[3]
        val sessions = n[4]
    }

    fun stats(): Stats {
        val numbers = LongArray(5)
        Native.decoderStats(handle, numbers)
        return Stats(numbers)
    }

    /** The oldest decoded frame not yet taken, or null. Close it when done. */
    fun nextFrame(): VideoFrame? {
        val size = IntArray(3)
        val timestamp = DoubleArray(1)
        val frame = Native.decoderNextFrame(handle, size, timestamp)
        return if (frame == 0L) null else VideoFrame(frame, size[0], size[1], size[2] != 0, timestamp[0])
    }

    override fun close() {
        if (handle != 0L) Native.decoderDestroy(handle)
        handle = 0
    }
}

/**
 * One decoded frame: `width` by `height` is the whole frame, twice the
 * picture's height, colour on top and alpha below.
 */
class VideoFrame internal constructor(
    private var handle: Long,
    val width: Int,
    val height: Int,
    /** The frame carries distances in the lower half's colour. */
    val distances: Boolean,
    /** As the packet's header gave it: phone clock, seconds. */
    val timestamp: Double,
) : AutoCloseable {

    /**
     * Copies the two planes, rows without padding, into direct buffers:
     * `luma` takes width by height bytes; `chroma` width by height / 2,
     * blue and red taking turns.
     */
    fun copyTo(luma: ByteBuffer, chroma: ByteBuffer): Boolean =
        Native.frameCopy(handle, luma, chroma) == OnlookerCore.OK

    override fun close() {
        if (handle != 0L) Native.frameRelease(handle)
        handle = 0
    }
}
