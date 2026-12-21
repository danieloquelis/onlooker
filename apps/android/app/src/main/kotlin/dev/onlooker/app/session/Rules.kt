package dev.onlooker.app.session

/**
 * Whether to tell the person filming that the camera can't see enough:
 * the tracker has not tracked for `DELAY` seconds without a break. It is
 * a hint on the pairing screen, and decides nothing else.
 */
class CameraHint {
    private var since = Double.NaN

    /** `now`: the phone's clock, seconds. */
    fun cantSee(tracking: Boolean, now: Double): Boolean {
        if (tracking) {
            since = Double.NaN
            return false
        }
        if (since.isNaN()) since = now
        return now - since >= DELAY
    }

    companion object {
        /** Seconds. Chosen, not measured: the iPhone app's number. */
        const val DELAY = 2.0
    }
}

/**
 * The code on the screen when the person filming asks to pair again. A
 * code left in view makes the headset pair again and again, so it closes
 * by itself: when the headset's alignment has locked once more than when
 * the code was asked for (PROTOCOL.md, `ping`, `pn`), "Lined up" shows for
 * `HOLD` seconds and the code goes. A headset that does not count its
 * locks leaves it to the Done button.
 */
class PairAgain {
    /** The code is up because the person asked. */
    var asked = false
        private set

    /** The headset has lined up again; the code is about to go. */
    var linedUp = false
        private set

    private var locksWhenAsked: Int? = null
    private var linedAt = Double.NaN

    /** `locks`: the headset's count now, null if its pings do not say. */
    fun ask(locks: Int?) {
        asked = true
        linedUp = false
        locksWhenAsked = locks
        linedAt = Double.NaN
    }

    fun done() {
        asked = false
        linedUp = false
        locksWhenAsked = null
        linedAt = Double.NaN
    }

    /**
     * `locked`: the headset says its alignment is locked. True at the
     * moment the code goes.
     */
    fun tick(locked: Boolean, locks: Int?, now: Double): Boolean {
        if (!asked) return false
        val before = locksWhenAsked
        if (!linedUp && locked && locks != null && before != null && locks > before) {
            linedUp = true
            linedAt = now
        }
        if (linedUp && now - linedAt >= HOLD) {
            done()
            return true
        }
        return false
    }

    companion object {
        /** How long "Lined up" shows, seconds. Chosen: the iPhone app's number. */
        const val HOLD = 1.0
    }
}

/**
 * Pictures a second and their delay, over the last `SPAN` seconds, for
 * the camera screen's top bar. Pictures are added on the drawing thread
 * and read on the main one.
 */
class ShownPictures {
    private val shown = ArrayDeque<DoubleArray>()

    /** One picture shown at `now`, `delay` seconds after its camera image was taken. */
    @Synchronized fun add(now: Double, delay: Double) {
        shown.addLast(doubleArrayOf(now, delay))
    }

    /** Pictures a second, and the mean delay in milliseconds (0 if none). */
    @Synchronized fun read(now: Double): Pair<Int, Int> {
        while (shown.isNotEmpty() && now - shown.first()[0] > SPAN) shown.removeFirst()
        if (shown.isEmpty()) return 0 to 0
        val mean = shown.sumOf { it[1] } / shown.size
        return Math.round(shown.size / SPAN).toInt() to Math.round(mean * 1000).toInt()
    }

    companion object {
        /** Seconds: the iPhone app's status interval. */
        const val SPAN = 0.5
    }
}
