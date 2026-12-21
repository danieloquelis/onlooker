package dev.onlooker.app.session

import kotlin.math.sqrt

/**
 * Watches the tracker's positions, one for each camera frame, for the
 * moments it corrects its map. After a correction the headset's alignment
 * no longer fits the phone's world.
 *
 * Two things are counted. A jump: a step that differs from the step before
 * it by more than `JUMP_METRES`, which raises the pose's epoch
 * (PROTOCOL.md, `pose`). And the tracker's small corrections, which take
 * one frame each and are added up as arrows into `shift`.
 *
 * From one thread: the tracker's.
 */
class TrackerSteps {
    /** How many jumps there have been. */
    var jumps = 0
        private set

    /** How far the small corrections have moved the world since `clear`, metres. */
    var shift = 0f
        private set

    private var before: FloatArray? = null
    private var step: FloatArray? = null

    // The last three positions that tracked, oldest first, and the sum.
    private val recent = ArrayDeque<FloatArray>()
    private val moved = FloatArray(3)

    /** Starts the sum again: the headset has just lined up. */
    fun clear() {
        moved.fill(0f)
        shift = 0f
    }

    /** Nothing before now counts: the map is another, or the tracker lost its place. */
    fun forget() {
        before = null
        step = null
        recent.clear()
    }

    /**
     * One frame's position; null if the frame does not track, since the
     * pose is not one then. True if this step is a jump.
     */
    fun add(position: FloatArray?): Boolean {
        if (position == null) {
            forget()
            return false
        }
        lone(position)
        val last = before
        val now = if (last == null) null else FloatArray(3) { position[it] - last[it] }
        val was = step
        val jumped = now != null && was != null && distance(now, was) > JUMP_METRES
        if (jumped) jumps++
        before = position
        // The step of a jump is not one to compare the next with: the step
        // back to the hand's own pace would count as a second jump.
        step = if (jumped) null else now
        return jumped
    }

    // The tracker corrects its map in steps that take one frame: the pose
    // moves several millimetres between two frames, with a hand's small
    // steps before and after. `position` is the fourth of four frames in a
    // row; the step judged is the one between the second and the third.
    private fun lone(position: FloatArray) {
        recent.addLast(position)
        if (recent.size < 4) return
        val (a, b, c, d) = recent
        recent.removeFirst()
        val step = distance(b, c)
        val beside = maxOf(distance(a, b), distance(c, d), STEP_FLOOR_METRES)
        if (step < LONE_STEP_METRES || step < LONE_STEP_TIMES * beside) return
        for (i in 0 until 3) moved[i] += c[i] - b[i]
        shift = sqrt(moved[0] * moved[0] + moved[1] * moved[1] + moved[2] * moved[2])
    }

    private fun distance(a: FloatArray, b: FloatArray): Float {
        val x = a[0] - b[0]
        val y = a[1] - b[1]
        val z = a[2] - b[2]
        return sqrt(x * x + y * y + z * z)
    }

    companion object {
        /** The step that raises the epoch: 2 cm (PROTOCOL.md, `pose`). */
        const val JUMP_METRES = 0.02f

        /**
         * A one-frame step of the tracker's is at least this long, metres,
         * and this many times the longer of the steps on its two sides.
         * Measured on a Galaxy S24 carried by hand, at 30 frames a second:
         * a hand's own steps beside a correction were 1 to 3 mm, the
         * corrections 4 to 24 mm and now and then far more (README.md,
         * "The picture"). A phone moved fast hides the small ones.
         */
        const val LONE_STEP_METRES = 0.004f
        const val LONE_STEP_TIMES = 4f

        /** Steps beside a correction count as at least this long: the tracker's own unrest. */
        const val STEP_FLOOR_METRES = 0.0005f

        /**
         * The person filming is told to pair again when the corrections
         * add up to this, metres: the step that raises the epoch
         * (PROTOCOL.md, `pose`).
         */
        const val SHIFT_TOLD_METRES = 0.02f
    }
}
