package dev.onlooker.app.sound

/**
 * Sound at one rate made into the same sound at another, block after block.
 * 16 bits a sample, the channels taking turns; the channels stay as they
 * are.
 *
 * It draws a straight line between two neighbouring samples and reads the
 * new sample off it (linear interpolation). That is cheap and has no delay
 * to speak of, but it is not what a studio converter does: high notes come
 * out a little quieter, and some false high tones are added (images when
 * the rate goes up, aliasing when it goes down). For speech and a game's
 * sound from 24,000 to 48,000 a second this is hard to hear.
 *
 * The last sample of a block and the place between samples are kept for the
 * next block, so there is no click where blocks meet. The counts in and out
 * match over time, not block by block. Uses no Android class.
 */
class SoundResampler(val from: Int, val to: Int, val channels: Int) {
    /** The last sample of the block before, for each channel. */
    private val last = ShortArray(channels)
    private var primed = false

    /**
     * Where the next sample out lies, counted in steps of 1/`to` of a
     * sample in, from the last sample of the block before. Whole numbers
     * only, so nothing drifts over a long take.
     */
    private var phase = 0L

    /**
     * The next `frames` samples for each channel in, the next samples out:
     * an array holding exactly those. With equal rates, `samples` itself
     * if it holds exactly `frames`.
     */
    fun convert(samples: ShortArray, frames: Int): ShortArray {
        if (frames <= 0) return ShortArray(0)
        if (from == to) return if (samples.size == frames * channels) samples else samples.copyOf(frames * channels)
        if (!primed) {
            // The first sample out is the first sample in.
            for (c in 0 until channels) last[c] = samples[c]
            phase = to.toLong()
            primed = true
        }
        // A sample out needs the samples in on both sides of it. Number k
        // is the last sample of the block before for k = 0, and sample
        // k - 1 of this block otherwise.
        val end = frames.toLong() * to
        val count = if (phase < end) ((end - phase + from - 1) / from).toInt() else 0
        val out = ShortArray(count * channels)
        var at = phase
        for (i in 0 until count) {
            val k = (at / to).toInt()
            val part = at % to
            for (c in 0 until channels) {
                val a = if (k == 0) last[c].toLong() else samples[(k - 1) * channels + c].toLong()
                val b = samples[k * channels + c].toLong()
                out[i * channels + c] = (a + (b - a) * part / to).toInt().toShort()
            }
            at += from
        }
        phase = at - end
        for (c in 0 until channels) last[c] = samples[(frames - 1) * channels + c]
        return out
    }
}
