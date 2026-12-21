package dev.onlooker.app.sound

import org.junit.Assert.assertEquals
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.sin

class SoundHelpersTest {
    @Test fun heldSoundKeepsOnlyTheLastStretch() {
        val held = HeldSound<Int>(keep = 1.0)
        // Eighths of a second, which a double holds exactly.
        for (i in 0 until 30) held.add(i * 0.125, i)
        // The newest is at 3.625: what is from before 2.625 has gone.
        val kept = held.take()
        assertEquals(21, kept.first())
        assertEquals(29, kept.last())
        assertEquals(0, held.size)
    }

    @Test fun equalRatesPassTheSamplesOn() {
        val samples = ShortArray(8) { it.toShort() }
        assertSame(samples, SoundResampler(48000, 48000, 2).convert(samples, 4))
    }

    @Test fun halvingTheRateGivesHalfTheSamplesAcrossBlocks() {
        val resampler = SoundResampler(48000, 24000, 1)
        var out = 0
        // Blocks of an odd length, so the edges fall between samples.
        repeat(100) { out += resampler.convert(ShortArray(481), 481).size }
        assertTrue("got $out", abs(out - 48100 / 2) <= 1)
    }

    @Test fun aToneKeepsItsPitchAndHasNoClicksAtBlockEdges() {
        val from = 48000
        val to = 24000
        val resampler = SoundResampler(from, to, 1)
        val tone = 440.0
        val out = ArrayList<Short>()
        var n = 0
        repeat(50) {
            val block = ShortArray(480) { (10000 * sin(2 * PI * tone * (n + it) / from)).toInt().toShort() }
            n += 480
            resampler.convert(block, 480).forEach(out::add)
        }
        // Each sample out is near the tone at its own moment. Between two
        // samples of a 440 Hz tone at 48000 a second, a straight line is
        // off by under 1 in 1000 of the height.
        var worst = 0.0
        for (i in out.indices) worst = maxOf(worst, abs(out[i] - 10000 * sin(2 * PI * tone * i / to)))
        assertTrue("worst $worst", worst < 30)
    }

    @Test fun twoChannelsStayApart() {
        val resampler = SoundResampler(48000, 24000, 2)
        val block = ShortArray(960) { if (it % 2 == 0) 1000 else -2000 }
        val out = resampler.convert(block, 480)
        for (i in out.indices) assertEquals(if (i % 2 == 0) 1000 else -2000, out[i].toInt())
    }
}
