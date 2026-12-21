package dev.onlooker.app.tracking

import kotlin.math.sqrt

/**
 * Whether the phone stands still, from its gyroscope alone.
 *
 * The tracker cannot say: on a tripod its place wanders by tens of
 * centimetres while nothing moves (README.md, "Standing still"). The
 * gyroscope can. Footsteps shake a tripod for a second or two and then it
 * is quiet again; a hand is never quiet.
 *
 * The readings are taken a second at a time, by their own times. The phone
 * has moved once the root-mean-square turn rate was over `LINE` in each of
 * the last `SECONDS` seconds, and stands still once it was under it in
 * each of them. In between, it is what it was. It starts as moved.
 *
 * `turned` is called on the sensor's thread; `still` is read from any.
 */
class StillRule {
    @Volatile var still = false
        private set

    private var second = Long.MIN_VALUE
    private var squares = 0.0
    private var readings = 0
    // The seconds in a row that were over the line (positive) or under it (negative).
    private var run = 0

    /** One gyroscope reading: the turn rates about the phone's axes, rad/s, and its time, ns. */
    @Synchronized
    fun turned(x: Float, y: Float, z: Float, time: Long) {
        val now = Math.floorDiv(time, SECOND)
        if (now != second) {
            // A gap in the readings is not a second that was quiet: start again.
            if (now != second + 1) run = 0
            else if (readings > 0) close(sqrt(squares / readings))
            second = now
            squares = 0.0
            readings = 0
        }
        squares += (x * x + y * y + z * z).toDouble()
        readings++
    }

    /** The readings stopped: nothing before now counts, and the phone may have moved. */
    @Synchronized
    fun forget() {
        second = Long.MIN_VALUE
        run = 0
        still = false
    }

    private fun close(rate: Double) {
        val over = rate > LINE
        run = if (over) maxOf(run, 0) + 1 else minOf(run, 0) - 1
        if (run >= SECONDS) still = false
        if (run <= -SECONDS) still = true
    }

    companion object {
        private const val SECOND = 1_000_000_000L

        /**
         * The turn rate between a phone that stands and one in a hand,
         * rad/s, root mean square over a second, and how many seconds in a
         * row decide. Measured on a Galaxy S24 (README.md, "Standing
         * still"): on a tripod, with a person walking beside it, the
         * quietest of any three seconds in a row reached 0.0061 at most;
         * in a hand held as still as it could be, it was never under
         * 0.0176. Two seconds in a row do not part the two: footsteps
         * shook the tripod for that long.
         */
        const val LINE = 0.012
        const val SECONDS = 3
    }
}

/**
 * Holds the phone's pose while it stands still (StillRule), so that the
 * tracker's wandering does not reach the headset.
 *
 * While the phone stands, every frame gets the pose it had when it came to
 * rest. When it moves again, the tracker's poses are used once more,
 * carried by the rigid step that puts the tracker's pose from before the
 * move onto the held one: what the tracker drifted by while the phone
 * stood is taken out, and the pose goes on from where it was held.
 *
 * The rule needs `StillRule.SECONDS` to see a move. The pose from before
 * the move is the tracker's from that long ago.
 *
 * From one thread: the tracker's.
 */
class StillHold(private val rule: StillRule) {
    /** Whether the newest frame's pose was the held one. */
    var holding = false
        private set

    /** How many times a hold has ended. */
    var releases = 0
        private set

    /** How far the tracker's pose, carried, is from the held one, metres; 0 while nothing is held. */
    var wander = 0f
        private set

    private class Pose(val time: Long, val p: FloatArray, val q: FloatArray)

    // The tracker's own poses of the last few seconds, oldest first.
    private val recent = ArrayDeque<Pose>()
    private var held: Pose? = null
    // The rigid step from the tracker's space to the one the poses go out in.
    private var stepP = floatArrayOf(0f, 0f, 0f)
    private var stepQ = floatArrayOf(0f, 0f, 0f, 1f)

    /** Nothing before now counts: the tracker's map is another, or the tracker stopped. */
    fun forget() {
        recent.clear()
        held = null
        holding = false
        wander = 0f
        stepP = floatArrayOf(0f, 0f, 0f)
        stepQ = floatArrayOf(0f, 0f, 0f, 1f)
    }

    /**
     * One frame that tracks: its time, ns, and the tracker's pose. Gives
     * the pose to use, as position and rotation.
     */
    fun pose(time: Long, position: FloatArray, rotation: FloatArray): Pair<FloatArray, FloatArray> {
        recent.addLast(Pose(time, position, rotation))
        while (recent.size > 1 && time - recent[1].time >= KEPT) recent.removeFirst()

        val still = rule.still
        val was = held
        if (still && was == null) {
            held = Pose(time, carriedP(position), mul(stepQ, rotation))
        } else if (!still && was != null) {
            // The tracker's pose from before the move goes onto the held one.
            val before = recent.first()
            stepQ = normal(mul(was.q, conjugate(before.q)))
            val turned = turn(stepQ, before.p)
            stepP = FloatArray(3) { was.p[it] - turned[it] }
            held = null
            releases++
        }
        val carried = carriedP(position)
        val now = held
        holding = now != null
        wander = if (now == null) 0f else distance(carried, now.p)
        return if (now != null) now.p to now.q else carried to normal(mul(stepQ, rotation))
    }

    private fun carriedP(p: FloatArray): FloatArray {
        val turned = turn(stepQ, p)
        return FloatArray(3) { turned[it] + stepP[it] }
    }

    companion object {
        /** The tracker's poses are kept this long, ns: as long as the rule takes to see a move. */
        const val KEPT = StillRule.SECONDS * 1_000_000_000L

        // Rotations are x, y, z, w.

        private fun mul(a: FloatArray, b: FloatArray) = floatArrayOf(
            a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
            a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
            a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
            a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2],
        )

        private fun conjugate(q: FloatArray) = floatArrayOf(-q[0], -q[1], -q[2], q[3])

        private fun normal(q: FloatArray): FloatArray {
            val n = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3])
            return FloatArray(4) { q[it] / n }
        }

        private fun turn(q: FloatArray, v: FloatArray): FloatArray {
            val r = mul(mul(q, floatArrayOf(v[0], v[1], v[2], 0f)), conjugate(q))
            return floatArrayOf(r[0], r[1], r[2])
        }

        private fun distance(a: FloatArray, b: FloatArray): Float {
            val x = a[0] - b[0]
            val y = a[1] - b[1]
            val z = a[2] - b[2]
            return sqrt(x * x + y * y + z * z)
        }
    }
}
