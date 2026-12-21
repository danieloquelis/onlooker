package dev.onlooker.app.pairing

import android.os.Build
import dev.onlooker.app.core.PhoneLink
import dev.onlooker.app.picture.PeopleInFront
import dev.onlooker.app.picture.PictureFeed
import dev.onlooker.app.session.TakeLog
import dev.onlooker.app.session.TrackerSteps
import dev.onlooker.app.tracking.CameraFrame
import dev.onlooker.app.tracking.PhoneClock
import java.security.SecureRandom
import kotlin.math.roundToLong

/**
 * The phone's side of a pairing: the key, the link listening with it, the
 * world the tracker is in, and the poses that go out for each camera
 * frame. It lives as long as the app's process, so the app can go to the
 * back and come to the front without the headset having to see the code
 * again (PROTOCOL.md, "Keeping a pairing"). Call close when done.
 *
 * `frame` is called on the tracker's thread, the rest on the main thread.
 */
class PairingSession(val profile: PhoneProfile?, val key: String, private val log: TakeLog?) : AutoCloseable {
    private val link: PhoneLink = PhoneLink.open(PhoneClock.now())

    /** The headset's pictures, decoded, and its sound. */
    val pictures = PictureFeed(link)

    /** What a debug build may show of the poses. Written on the tracker's thread. */
    class Counts {
        @Volatile var frames = 0L
        @Volatile var tracking = 0L
        @Volatile var keys = 0L
        @Volatile var sent = 0L
        @Volatile var epoch = 0
        @Volatile var intr: FloatArray? = null
        /** Where the lens was at the newest frame that tracked, in the tracker's world, metres. */
        @Volatile var position: FloatArray? = null
    }

    val counts = Counts()

    @Volatile private var world = newWorld()
    private var intr: FloatArray? = null
    private var map = -1
    private var epoch = 0
    private var lastKey = Double.NEGATIVE_INFINITY
    private val steps = TrackerSteps()
    @Volatile private var mapGone = false
    @Volatile private var clearAsked = false
    @Volatile private var takesSound = true

    /**
     * The phone's own record: a headset has lined up with the world the
     * tracker is in. It goes with the world, or when the headset says it
     * has dropped its pairing.
     */
    @Volatile var paired = false
        private set

    /** Whether the newest camera frame tracked. Written on the tracker's thread. */
    @Volatile var tracking = false
        private set

    /** How many times the tracker has corrected its map with a jump. */
    @Volatile var jumps = 0
        private set

    /** How far the tracker's small corrections have moved the world since `clearShift`, metres. */
    @Volatile var shift = 0f
        private set

    /** Starts the sum of the tracker's corrections again: the headset has just lined up. */
    fun clearShift() {
        clearAsked = true
    }

    init {
        link.setKey(key)
        sendDetails()
        log?.write("world", "id" to world)
    }

    /** Whether the phone takes the headset's sound (PROTOCOL.md, `snd`). The headset is told at once. */
    fun takeSound(takes: Boolean) {
        if (takesSound == takes) return
        takesSound = takes
        sendDetails()
    }

    /**
     * Takes the link's events. True if a headset has just read the code:
     * the tracker must start again with a clean map (PROTOCOL.md, `hello`).
     */
    fun cleanMapAsked(): Boolean {
        var asked = false
        while (true) {
            val now = PhoneClock.now()
            val event = link.nextEvent(now) ?: break
            when (event.kind) {
                PhoneLink.Event.HELLO -> {
                    log?.writeAt("hello", now, "reset" to event.reset)
                    if (event.reset) asked = true
                }
                PhoneLink.Event.VIDEO_OPENED -> log?.writeAt("videoOpen", now)
                PhoneLink.Event.VIDEO_CLOSED -> log?.writeAt("videoClose", now)
                PhoneLink.Event.LOST -> log?.writeAt("lost", now)
                PhoneLink.Event.BYE -> {
                    log?.writeAt("bye", now, "forget" to event.forget)
                    // The headset has dropped its pairing: the code again.
                    if (event.forget) paired = false
                }
            }
        }
        if (!paired && link.linedUp(world)) {
            paired = true
            log?.write("paired", "world" to world)
        }
        return asked
    }

    /** The link as it stands. */
    fun state(): PhoneLink.State = link.state()

    /**
     * What the phone shows (PROTOCOL.md, "What the phone shows").
     * `pictures`: the headset's pictures are arriving. The tracker is
     * finding its place when a headset has lined up with its world and the
     * newest camera frame does not track.
     */
    fun stage(pictures: Boolean): PhoneLink.Stage = link.stage(paired, paired && !tracking, pictures, world)

    /** The session is stopping: the headset shows the link lost at once, and keeps its pairing. */
    fun sayGoodbye() {
        link.sendBye(forget = false)
        log?.write("goodbye")
    }

    /** The app is in front again: the listening sockets are made anew, in case the system took them. */
    fun returned() {
        link.reopen()
        log?.write("returned")
    }

    /** The tracker has been closed: its next frame is in another map, whatever it counts. */
    fun trackerClosed() {
        mapGone = true
    }

    /** One camera frame: its pose goes to the headset. True if it is a key frame. */
    fun frame(f: CameraFrame): Boolean {
        if (f.map != map || mapGone) {
            // A clean map: another world, and nothing before it counts.
            if (map >= 0) {
                world = newWorld()
                paired = false
                epoch++
                // The headset names this world when it says what its
                // alignment was made in.
                sendDetails()
                log?.writeAt("world", f.time, "id" to world)
            }
            map = f.map
            mapGone = false
            steps.forget()
        }
        if (intr == null || !intr.contentEquals(f.intr)) {
            intr = f.intr
            sendDetails()
        }
        if (clearAsked) {
            clearAsked = false
            steps.clear()
        }
        val tracks = f.state == TRACKING
        if (tracks != tracking) log?.writeAt("tracking", f.time, "state" to f.state)
        tracking = tracks
        // The phone moved after standing still: the step to this pose is
        // its own, not the tracker correcting its map.
        if (f.released) steps.forget()
        // Only frames that track count: while the tracker finds its place
        // the pose is not one.
        if (steps.add(if (tracks) f.position else null)) epoch++
        jumps = steps.jumps
        shift = steps.shift

        val key = f.time - lastKey >= KEY_FRAME_DUE
        if (key) lastKey = f.time
        // Five decimals, as the wire carries it.
        val pt = (f.time * 1e5).roundToLong() / 1e5
        val sent = link.sendPose(pt, f.position, f.rotation, f.state, epoch, key)

        counts.frames++
        if (tracks) {
            counts.tracking++
            counts.position = f.position
        }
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
        if (profile != null) link.setDetails(
            PhoneLink.Details(Build.MODEL, QR_MM, profile.leverMm, intr, takesSound = takesSound,
                takesDepth = PeopleInFront.on, takesWearer = PeopleInFront.on, world = world),
        )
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

        /** The id of one tracking map: 16 hex digits (PROTOCOL.md, `w`). */
        private fun newWorld(): String = "%016x".format(SecureRandom().nextLong())
    }
}
