package dev.onlooker.app.pairing

import android.os.Build
import dev.onlooker.app.core.PhoneLink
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

    private var world = newWorld()
    private var intr: FloatArray? = null
    private var map = -1
    private var epoch = 0
    private var lastKey = Double.NEGATIVE_INFINITY
    private var before: FloatArray? = null
    private var step: FloatArray? = null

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

    /** One camera frame: its pose goes to the headset. */
    fun frame(f: CameraFrame) {
        if (f.map != map) {
            // A clean map: another world, and nothing before it counts.
            if (map >= 0) {
                world = newWorld()
                epoch++
            }
            map = f.map
            before = null
            step = null
        }
        if (intr == null || !intr.contentEquals(f.intr)) {
            intr = f.intr
            sendDetails()
        }
        // The tracker correcting its map shows as a step that differs from
        // the step before it by more than a hand can do in one frame. Only
        // frames that track count: while it finds its place the pose is
        // not one.
        if (f.state != TRACKING) {
            before = null
            step = null
        } else {
            val last = before
            val now = if (last == null) null else FloatArray(3) { f.position[it] - last[it] }
            val was = step
            if (now != null && was != null) {
                val x = now[0] - was[0]
                val y = now[1] - was[1]
                val z = now[2] - was[2]
                if (sqrt(x * x + y * y + z * z) > JUMP_METRES) epoch++
            }
            before = f.position
            step = now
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
    }

    // Without the lever the headset cannot place the lens, so a model that
    // is not known answers no hello. The lens's numbers are absent until
    // the first camera frame.
    private fun sendDetails() {
        if (profile != null) link.setDetails(PhoneLink.Details(Build.MODEL, QR_MM, profile.leverMm, intr, world = world))
    }

    override fun close() = link.close()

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

        /** The id of one tracking map: 16 hex digits (PROTOCOL.md, `w`). */
        private fun newWorld(): String = "%016x".format(SecureRandom().nextLong())
    }
}
