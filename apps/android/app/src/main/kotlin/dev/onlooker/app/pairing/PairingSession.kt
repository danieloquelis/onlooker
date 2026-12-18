package dev.onlooker.app.pairing

import android.os.Build
import dev.onlooker.app.core.PhoneLink
import dev.onlooker.app.picture.PictureFeed
import dev.onlooker.app.tracking.CameraFrame
import dev.onlooker.app.tracking.PhoneClock
import java.security.SecureRandom
import kotlin.math.roundToLong
import kotlin.math.sqrt

/**
 * The phone's side of one pairing: a key, the link listening with it, and
 * the poses that go out for each camera frame. The key is made anew for
 * each session and is not kept. Call close when done.
 *
 * `frame` is called on the tracker's thread, the rest on the main thread.
 */
class PairingSession(val profile: PhoneProfile?) : AutoCloseable {
    val key: String = SessionKey.make()
    private val link: PhoneLink = PhoneLink.open(PhoneClock.now())

    /** The headset's pictures, decoded. */
    val pictures = PictureFeed(link)

    /** What a debug build may show of the poses. Written on the tracker's thread. */
    class Counts {
        @Volatile var frames = 0L
        @Volatile var tracking = 0L
        @Volatile var keys = 0L
        @Volatile var sent = 0L
        @Volatile var epoch = 0
        @Volatile var intr: FloatArray? = null
    }

    val counts = Counts()

    @Volatile private var world = newWorld()
    private var intr: FloatArray? = null
    private var map = -1
    private var epoch = 0
    private var lastKey = Double.NEGATIVE_INFINITY
    private var before: FloatArray? = null
    private var step: FloatArray? = null

    /**
     * How many times the tracker has corrected its map with a jump. After
     * one, the headset's alignment no longer fits. Written on the
     * tracker's thread.
     */
    @Volatile var jumps = 0
        private set

    /**
     * How far the tracker's corrections have moved the phone's world since
     * `clearShift`, metres: its one-frame steps, added up as arrows. Written
     * on the tracker's thread.
     */
    @Volatile var shift = 0f
        private set

    // The last three positions that tracked, oldest first, and the sum.
    private val recent = ArrayDeque<FloatArray>()
    private val moved = FloatArray(3)
    @Volatile private var clearAsked = false

    /** Starts the sum again: the headset has just lined up. */
    fun clearShift() {
        clearAsked = true
    }

    // The tracker corrects its map in steps that take one frame: the pose
    // moves several millimetres between two frames, with a hand's small
    // steps before and after. `position` is the fourth of four frames in a
    // row; the step judged is the one between the second and the third.
    private fun addStep(position: FloatArray?) {
        if (clearAsked) {
            clearAsked = false
            moved.fill(0f)
            shift = 0f
        }
        if (position == null) {
            recent.clear()
            return
        }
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

    init {
        link.setKey(key)
        sendDetails()
    }

    /**
     * Takes the link's events. True if a headset has just read the code:
     * the tracker must start again with a clean map (PROTOCOL.md, `hello`).
     */
    fun cleanMapAsked(): Boolean {
        var asked = false
        while (true) {
            val event = link.nextEvent(PhoneClock.now()) ?: break
            if (event.kind == PhoneLink.Event.HELLO && event.reset) asked = true
        }
        return asked
    }

    /** Whether a headset is there. */
    fun headsetHeard(): Boolean = link.state().let { it.headsetKnown && !it.lost }

    /** Where the headset's pairing stands, as its pings say. */
    class Pairing(
        /**
         * The headset has an alignment, made in the map the tracker has
         * now. It stays so while the headset pairs again.
         */
        val lined: Boolean,
        /** How many times the headset's alignment has locked. */
        val locks: Int,
    )

    fun pairing(): Pairing = link.state().let {
        Pairing(
            lined = it.pairingKnown && it.pairingWorld.isNotEmpty() && it.pairingWorld == world,
            locks = if (it.pairingKnown) it.pairings else 0,
        )
    }

    /** One camera frame: its pose goes to the headset. True if it is a key frame. */
    fun frame(f: CameraFrame): Boolean {
        if (f.map != map) {
            // A clean map: another world, and nothing before it counts.
            if (map >= 0) {
                world = newWorld()
                epoch++
                // The headset names this world when it says what its
                // alignment was made in.
                sendDetails()
            }
            map = f.map
            before = null
            step = null
            addStep(null)
        }
        if (intr == null || !intr.contentEquals(f.intr)) {
            intr = f.intr
            sendDetails()
        }
        // The tracker correcting its map shows as a step that differs from
        // the step before it by more than a hand can do in one frame. Only
        // frames that track count: while it finds its place the pose is
        // not one.
        addStep(if (f.state == TRACKING) f.position else null)
        if (f.state != TRACKING) {
            before = null
            step = null
        } else {
            val last = before
            val now = if (last == null) null else FloatArray(3) { f.position[it] - last[it] }
            val was = step
            var jumped = false
            if (now != null && was != null) {
                val x = now[0] - was[0]
                val y = now[1] - was[1]
                val z = now[2] - was[2]
                jumped = sqrt(x * x + y * y + z * z) > JUMP_METRES
            }
            if (jumped) {
                epoch++
                jumps++
            }
            before = f.position
            // The step of a jump is not one to compare the next with: the
            // step back to the hand's own pace would count as a second jump.
            step = if (jumped) null else now
        }

        val key = f.time - lastKey >= KEY_FRAME_DUE
        if (key) lastKey = f.time
        // Five decimals, as the wire carries it.
        val pt = (f.time * 1e5).roundToLong() / 1e5
        val sent = link.sendPose(pt, f.position, f.rotation, f.state, epoch, key)

        counts.frames++
        if (f.state == TRACKING) counts.tracking++
        if (key) counts.keys++
        if (sent) counts.sent++
        counts.epoch = epoch
        counts.intr = f.intr
        return key
    }

    // Without the lever the headset cannot place the lens, so a model that
    // is not known answers no hello. The lens's numbers are absent until
    // the first camera frame.
    private fun sendDetails() {
        if (profile != null) link.setDetails(PhoneLink.Details(Build.MODEL, QR_MM, profile.leverMm, intr, world = world))
    }

    override fun close() {
        pictures.close()
        link.close()
    }

    companion object {
        /** The code's width as drawn, millimetres (PROTOCOL.md, `s`). */
        const val QR_MM = 50f

        const val TRACKING = 2

        /**
         * A camera frame is a key frame when at least this long has passed
         * since the last one, seconds: three quarters of a thirtieth of a
         * second. Every frame of a camera at 30 a second, every second one
         * at 60 (PROTOCOL.md, `k`).
         */
        const val KEY_FRAME_DUE = 0.75 / 30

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

        /** The id of one tracking map: 16 hex digits (PROTOCOL.md, `w`). */
        private fun newWorld(): String = "%016x".format(SecureRandom().nextLong())
    }
}
