package dev.onlooker.app.tracking

import android.os.SystemClock

/**
 * The phone's clock, in seconds: the one every `pt` on the wire is in
 * (PROTOCOL.md, "Phone to headset"). Set from the date once, when the app
 * starts, and counting on from there with the time since boot, so it runs
 * steadily and does not go back when the app starts again.
 *
 * ARCore stamps a camera frame with the time since boot, so a frame's time
 * goes on this clock by adding the same start.
 */
object PhoneClock {
    private val start: Double = System.currentTimeMillis() / 1e3 - SystemClock.elapsedRealtimeNanos() / 1e9

    fun now(): Double = of(SystemClock.elapsedRealtimeNanos())

    /** A time since boot in nanoseconds, as a camera frame carries it. */
    fun of(sinceBootNanos: Long): Double = start + sinceBootNanos / 1e9
}
