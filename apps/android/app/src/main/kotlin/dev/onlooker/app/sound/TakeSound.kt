package dev.onlooker.app.sound

import dev.onlooker.app.core.PhoneLink
import dev.onlooker.app.recording.MixedSound
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Sound that comes after a recording is asked for and before its first
 * picture is kept this long, in seconds: the first picture sets the file's
 * zero, and sound from after it belongs in the file. The iPhone app's
 * number (Tuning.soundKeptBeforeRecording). Chosen, not measured: a picture
 * is shown some 50 ms after its camera image, so a second is plenty.
 */
const val SOUND_KEPT_BEFORE_RECORDING = 1.0

/**
 * One recording's sound: the headset app's (PROTOCOL.md, "Sound"), the
 * phone's microphone, or both added together on one track (DESIGN.md,
 * "Sound").
 *
 * Each source's packets are made into the file's rate, placed by their
 * times on a track of the source's own, and added to the core's mix. What
 * the mix has finished goes to `output`, piece after piece without holes,
 * on the thread that brought the packet (or that called `start` or
 * `finish`). Each piece is an array of its own.
 *
 * `headset` and `microphone` may be called from two threads; so may the
 * rest. Sound from a source that is not taken is ignored.
 */
class TakeSound(
    /** The file's sound: samples a second, and 1 or 2 channels. */
    val rate: Int,
    val channels: Int,
    private val takesHeadset: Boolean,
    private val takesPhone: Boolean,
    private val output: MixedSound,
) : AutoCloseable {
    /** What happened to one source's sound, in samples at the file's rate. Readable from any thread. */
    class Counts internal constructor() {
        /** Packets put where their time said, not straight after the one before, once the source had sound in the file. */
        @Volatile var breaks = 0L
            internal set

        /** Samples of silence put where sound was missing. */
        @Volatile var silence = 0L
            internal set

        /** Samples left out because they overlapped the ones before, or came before the file's zero. */
        @Volatile var skipped = 0L
            internal set

        /** Samples the mix left out because their stretch was written already. */
        @Volatile var late = 0L
            internal set

        /** Packets taken from this source, held ones included. */
        @Volatile var packets = 0L
            internal set
    }

    val headsetCounts = Counts()
    val phoneCounts = Counts()

    /** Samples for each channel handed to the output. */
    @Volatile var written = 0L
        private set

    /** Packets left out whole: a format the mix does not take, or the core refused them. */
    @Volatile var dropped = 0L
        private set

    /** Pieces the mix gave at another place than straight after the one before. They were handed on in order all the same. */
    @Volatile var misplaced = 0L
        private set

    private class Packet(
        val headset: Boolean, val timestamp: Double, val rate: Int, val channels: Int,
        val samples: ShortArray, val frames: Int,
    )

    private class Stream(val index: Int, val track: SoundTrack, val counts: Counts) {
        var resampler: SoundResampler? = null

        /** The source has sound in the file. */
        var any = false
    }

    private val lock = Any()
    private val held = HeldSound<Packet>(SOUND_KEPT_BEFORE_RECORDING)
    private var started = false
    private var finished = false
    private var mix: SoundMix? = null
    private var headsetStream: Stream? = null
    private var phoneStream: Stream? = null

    /** A second of the file's sound: the most taken from the mix at a time. */
    private val taken = ShortArray(rate * channels)
    private val position = LongArray(1)

    /** Where the next piece for the output goes, in samples from the zero. */
    private var next = 0L

    /**
     * One sound packet of the headset's, as the picture feed gives it: its
     * samples little-endian from the buffer's position to its limit. They
     * are copied; the buffer is left as it was.
     */
    fun headset(sound: PhoneLink.Sound, bytes: ByteBuffer) {
        if (!takesHeadset || finished) return
        val shorts = bytes.duplicate().order(ByteOrder.LITTLE_ENDIAN).asShortBuffer()
        if (sound.channels < 1) return
        val frames = minOf(sound.frames, shorts.remaining() / sound.channels)
        if (frames <= 0) return
        val samples = ShortArray(frames * sound.channels)
        shorts.get(samples)
        take(Packet(true, sound.timestamp, sound.rate, sound.channels, samples, frames), mayKeep = true)
    }

    /**
     * One block of the phone's microphone: `frames` samples for each
     * channel, the first heard at `timestamp` (phone clock). `samples` may
     * be used again by the caller afterwards.
     */
    fun microphone(timestamp: Double, rate: Int, channels: Int, samples: ShortArray, frames: Int) {
        if (!takesPhone || finished) return
        if (frames <= 0 || channels < 1 || samples.size < frames * channels) return
        take(Packet(false, timestamp, rate, channels, samples, frames), mayKeep = false)
    }

    /**
     * The recording's first picture has come: `zero` is its time on the
     * phone's clock and the place of the track's first sample. Sound held
     * until now is put in. Once only; later calls do nothing.
     */
    fun start(zero: Double): Unit = synchronized(lock) {
        if (started || finished) return
        started = true
        val sources = (if (takesHeadset) 1 else 0) + (if (takesPhone) 1 else 0)
        val before = held.take()
        if (sources == 0) return
        mix = SoundMix.create(rate, channels, sources)
        if (mix == null) return
        if (takesHeadset) headsetStream = SoundTrack.create(zero, rate)?.let { Stream(0, it, headsetCounts) }
        if (takesPhone) phoneStream = SoundTrack.create(zero, rate)?.let { Stream(sources - 1, it, phoneCounts) }
        before.forEach(::write)
    }

    /** The recording ends: everything brought so far goes to the output, and the core's parts are let go. */
    fun finish(): Unit = synchronized(lock) {
        if (finished) return
        finished = true
        held.take()
        drain(all = true)
        headsetStream?.track?.close()
        phoneStream?.track?.close()
        headsetStream = null
        phoneStream = null
        mix?.close()
        mix = null
    }

    override fun close() = finish()

    /** `mayKeep`: the packet's samples are its own; otherwise they are copied before being held. */
    private fun take(packet: Packet, mayKeep: Boolean): Unit = synchronized(lock) {
        if (finished) return
        (if (packet.headset) headsetCounts else phoneCounts).packets++
        if (started) {
            write(packet)
        } else {
            val kept = if (mayKeep) packet else Packet(
                packet.headset, packet.timestamp, packet.rate, packet.channels,
                packet.samples.copyOf(packet.frames * packet.channels), packet.frames,
            )
            held.add(kept.timestamp, kept)
        }
    }

    /** Under the lock, after `start`. */
    private fun write(packet: Packet) {
        val stream = (if (packet.headset) headsetStream else phoneStream) ?: return
        val mix = mix ?: return
        if (packet.rate < 1 || packet.channels !in 1..MIX_CHANNELS_MOST) {
            dropped++
            return
        }
        var resampler = stream.resampler
        if (resampler == null || resampler.from != packet.rate || resampler.channels != packet.channels) {
            resampler = SoundResampler(packet.rate, rate, packet.channels)
            stream.resampler = resampler
        }
        val ready = resampler.convert(packet.samples, packet.frames)
        val frames = ready.size / packet.channels
        if (frames == 0) return
        val place = stream.track.place(packet.timestamp, frames)
        if (place == null) {
            dropped++
            return
        }
        val counts = stream.counts
        if (place.silence > 0 || place.skip > 0) {
            if (stream.any) counts.breaks++
            counts.silence += place.silence
            counts.skipped += place.skip
        }
        // Silence in pieces of a second at most, so a long gap needs no long array.
        var silence = place.silence
        while (silence > 0) {
            val piece = minOf(silence, rate)
            add(mix, stream, ShortArray(piece * packet.channels), piece, packet.channels)
            silence -= piece
        }
        val skip = minOf(place.skip, frames)
        if (frames > skip) {
            val kept = if (skip == 0) ready else ready.copyOfRange(skip * packet.channels, frames * packet.channels)
            add(mix, stream, kept, frames - skip, packet.channels)
            stream.any = true
        }
        drain(all = false)
    }

    /** The source's next samples, into the mix. */
    private fun add(mix: SoundMix, stream: Stream, samples: ShortArray, frames: Int, channels: Int) {
        val late = mix.add(stream.index, samples, frames, channels)
        if (late < 0) dropped++ else stream.counts.late += late
    }

    /** Hands on what the mix has finished: all of it when the recording ends. Under the lock. */
    private fun drain(all: Boolean) {
        val mix = mix ?: return
        while (true) {
            val frames = mix.take(all, taken, rate, position)
            if (frames <= 0) break
            if (position[0] != next) misplaced++
            output.samples(next, taken.copyOf(frames * channels), frames)
            next += frames
            written += frames
        }
    }

    private companion object {
        /** The mix takes sources of one or two channels (onlooker_sound_mix_add). */
        const val MIX_CHANNELS_MOST = 2
    }
}
