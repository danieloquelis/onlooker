package dev.onlooker.app.core

/**
 * The phone's side of the link (onlooker_phone_link): control over UDP,
 * video over TCP, on a thread of the core's own. docs/PROTOCOL.md.
 *
 * Every `now` is the phone's clock in seconds: the one camera frames are
 * stamped with. May be used from several threads, but video is taken from
 * one. Call close when done.
 */
class PhoneLink private constructor(private var handle: Long) : AutoCloseable {

    /** What the phone answers a hello with (PROTOCOL.md, `info`). */
    class Details(
        val model: String,
        /** The code's width as drawn, millimetres. */
        val qrMm: Float,
        /** Lens to the code's centre, camera frame, millimetres. */
        val leverMm: FloatArray,
        /** fx, fy, cx, cy, width, height in pixels; null until the first camera frame. */
        val intr: FloatArray?,
        val takesSound: Boolean = false,
        val takesDepth: Boolean = false,
        val noHands: Boolean = false,
        /** Asks the headset to say where its wearer is with each picture (nextWearer). */
        val takesWearer: Boolean = false,
        /** The world id of the phone's map; empty: none sent. */
        val world: String = "",
    )

    class Event(val kind: Int, val reset: Boolean, val forget: Boolean, val address: String) {
        companion object {
            const val HELLO = 1
            const val VIDEO_OPENED = 2
            const val VIDEO_CLOSED = 3
            const val LOST = 4
            const val BYE = 5
        }
    }

    /** onlooker_phone_link_state. */
    class State(n: LongArray, val headset: String, val pairingWorld: String) {
        val headsetKnown = n[0] != 0L
        val videoOpen = n[1] != 0L
        val pairingKnown = n[2] != 0L
        val pairing = n[3].toInt()
        val pairings = n[4].toInt()
        /** 1 drawing, 0 not, -1 if its pings do not say. */
        val drawing = n[5].toInt()
        val hellos = n[6]
        val pings = n[7]
        val posesSent = n[8]
        val badMessages = n[9]
        val videoConnections = n[10]
        val videoPackets = n[11]
        val videoBytes = n[12]
        val videoDropped = n[13]
        val badPackets = n[14]
        val soundPackets = n[15]
        val soundDropped = n[16]
        val socketsReopened = n[17]
        val hasKey = n[18] != 0L
        val lost = n[19] != 0L
        val headsetSessions = n[20].toInt()
        val unopened = n[21]
        val oldVersion = n[22]
        val videoRefused = n[23]
    }

    /** One video packet that went to the decoder. */
    class Packet(h: IntArray, t: DoubleArray) {
        val kind = h[0]
        val codec = h[1]
        val width = h[2]
        val height = h[3]
        val payloadSize = h[4]
        val distances = h[5] != 0
        /** Whether it gave a frame: take it with VideoDecoder.nextFrame. */
        val gaveFrame = h[6] != 0
        val timestamp = t[0]
        val poseTime = t[1]

        companion object {
            const val SETTINGS = 0
            const val KEY_FRAME = 1
            const val FRAME = 2
        }
    }

    /** The key the QR shows. Nothing is taken until it is set. */
    fun setKey(key: String): Boolean = Native.phoneLinkSetKey(handle, key) == OnlookerCore.OK

    /** Hellos are answered only once these are set. */
    fun setDetails(d: Details): Boolean =
        Native.phoneLinkSetDetails(
            handle, d.model, d.qrMm, d.leverMm, d.intr, d.takesSound, d.takesDepth, d.noHands, d.takesWearer, d.world,
        ) == OnlookerCore.OK

    /** One camera frame's pose. False if no headset has said hello yet. */
    fun sendPose(pt: Double, position: FloatArray, rotation: FloatArray, state: Int, epoch: Int, key: Boolean): Boolean =
        Native.phoneLinkSendPose(handle, pt, position, rotation, state, epoch, key) == OnlookerCore.OK

    fun sendBye(forget: Boolean): Boolean = Native.phoneLinkSendBye(handle, forget) == OnlookerCore.OK

    /** Makes the two listening sockets again. */
    fun reopen() {
        Native.phoneLinkReopen(handle)
    }

    /** The oldest event not yet taken, or null. */
    fun nextEvent(now: Double): Event? {
        val fields = IntArray(3)
        val address = arrayOfNulls<String>(1)
        if (Native.phoneLinkNextEvent(handle, now, fields, address) != OnlookerCore.OK) return null
        return Event(fields[0], fields[1] != 0, fields[2] != 0, address[0] ?: "")
    }

    fun state(): State {
        val numbers = LongArray(24)
        val texts = arrayOfNulls<String>(2)
        Native.phoneLinkState(handle, numbers, texts)
        return State(numbers, texts[0] ?: "", texts[1] ?: "")
    }

    /**
     * Where the wearer's head is at `timestamp`, the timestamp of the
     * picture it goes with (PROTOCOL.md, "The wearer's place"): in the
     * frame of the phone's camera, metres. The lens looks along -z.
     */
    class Wearer(val timestamp: Double, val x: Float, val y: Float, val z: Float) {
        /** The head's distance along the way the lens looks, as the content's distances are measured. */
        val metres: Float get() = -z
    }

    /**
     * The oldest wearer packet not yet taken, or null. A picture's is
     * there once decodeNextVideo has given that picture's packet.
     */
    fun nextWearer(): Wearer? {
        val out = DoubleArray(4)
        if (Native.phoneLinkNextWearer(handle, out) != OnlookerCore.OK) return null
        return Wearer(out[0], out[1].toFloat(), out[2].toFloat(), out[3].toFloat())
    }

    /**
     * Takes the oldest video packet not yet taken and hands it to the
     * decoder. Null if there is none. Every packet must go to the decoder,
     * in order, from one thread.
     */
    fun decodeNextVideo(decoder: VideoDecoder): Packet? {
        val header = IntArray(7)
        val times = DoubleArray(2)
        if (Native.decodeNextVideo(handle, decoder.handle, header, times) != OnlookerCore.OK) return null
        return Packet(header, times)
    }

    /** What the phone shows (onlooker_phone_stage). */
    enum class Stage { CODE, FINDING_ROOM, HEADSET_AWAY, NOT_LINED_UP, CONNECTING, RECEIVING }

    /**
     * The stage for the link as it stands (PROTOCOL.md, "What the phone
     * shows"). `paired`: the phone's own record that a headset has lined
     * up with `world`. `pictures`: the headset's pictures are arriving.
     */
    fun stage(paired: Boolean, findingRoom: Boolean, pictures: Boolean, world: String): Stage =
        Stage.entries.getOrElse(Native.phoneLinkStage(handle, paired, findingRoom, pictures, world)) { Stage.CODE }

    /** A headset is there and its alignment was made in `world`. */
    fun linedUp(world: String): Boolean = Native.phoneLinkLinedUp(handle, world)

    /** One sound packet as the link gave it: 16 bits a sample, the channels taking turns. */
    class Sound(val channels: Int, val rate: Int, val frames: Int, val timestamp: Double)

    /**
     * Takes the oldest sound packet not yet taken, its samples into `out`
     * (a direct buffer, little-endian). Null if there is none. From one
     * thread only.
     */
    fun nextSound(out: java.nio.ByteBuffer): Sound? {
        val format = IntArray(3)
        val timestamp = DoubleArray(1)
        if (Native.phoneLinkNextSound(handle, format, timestamp, out) != OnlookerCore.OK) return null
        return Sound(format[0], format[1], format[2], timestamp[0])
    }

    override fun close() {
        if (handle != 0L) Native.phoneLinkDestroy(handle)
        handle = 0
    }

    companion object {
        /** Listens on both ports (0: the protocol's). Throws if a port is taken. */
        fun open(now: Double, controlPort: Int = 0, videoPort: Int = 0): PhoneLink {
            val message = arrayOfNulls<String>(1)
            val handle = Native.phoneLinkCreate(controlPort, videoPort, now, message)
            if (handle == 0L) throw java.io.IOException(message[0] ?: "the link did not open")
            return PhoneLink(handle)
        }
    }
}
