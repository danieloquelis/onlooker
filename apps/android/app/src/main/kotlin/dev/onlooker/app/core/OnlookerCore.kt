package dev.onlooker.app.core

/** The core's C API (core/include/onlooker/onlooker.h), through JNI. */
object OnlookerCore {
    init {
        System.loadLibrary("onlooker_jni")
    }

    /** The core library's version. */
    external fun version(): String

    /** The protocol version the core speaks (docs/PROTOCOL.md). */
    external fun protocolVersion(): Int

    /** The key the stand-ins use when none is given. For tests only. */
    external fun standInKey(): String

    /** The control port of the protocol. */
    external fun controlPort(): Int

    /** The text the pairing code holds (PROTOCOL.md, "The pairing QR"), or null if the values do not make one. */
    external fun pairUrl(host: String, port: Int, key: String, sizeMm: Float): String?

    /**
     * The matrix, row by row, that takes a pixel of a picture as the headset
     * drew it to where it belongs in the camera image
     * (onlooker_picture_correction). `drawn` and `image` are the camera's
     * rotations (x, y, z, w) at the pose the picture was drawn from and at
     * the camera image; `intr` is fx, fy, cx, cy, width, height. Null if the
     * core cannot give one.
     */
    fun pictureCorrection(intr: FloatArray, drawn: FloatArray, image: FloatArray): FloatArray? {
        val out = FloatArray(9)
        return if (Native.pictureCorrection(intr, drawn, image, out) == OK) out else null
    }

    /**
     * The rule of depth's numbers, as the core has them (PROTOCOL.md,
     * "Distances"; onlooker_depth_rule_get): metres the levels are laid
     * over, the level at 0 m, the level for far or nothing, how close to
     * that still reads as far, the margin and the ramp in metres.
     */
    fun depthRule(): FloatArray = FloatArray(6).also { check(Native.depthRule(it) == OK) }

    /** onlooker_status: what a call that gives a status returns. */
    const val OK = 0
    const val NO_RESULT = 1
}

/** The functions behind PhoneLink, VideoDecoder and VideoFrame (cpp/onlooker_jni.cpp). */
internal object Native {
    init {
        System.loadLibrary("onlooker_jni")
    }

    external fun phoneLinkCreate(controlPort: Int, videoPort: Int, now: Double, message: Array<String?>): Long
    external fun phoneLinkDestroy(link: Long)
    external fun phoneLinkSetKey(link: Long, key: String): Int
    external fun phoneLinkSetDetails(
        link: Long, model: String, qrMm: Float, lever: FloatArray, intr: FloatArray?,
        takesSound: Boolean, takesDepth: Boolean, noHands: Boolean, takesWearer: Boolean, world: String,
    ): Int
    external fun phoneLinkNextWearer(link: Long, out: DoubleArray): Int
    external fun phoneLinkSendPose(
        link: Long, pt: Double, position: FloatArray, rotation: FloatArray, state: Int, epoch: Int, key: Boolean,
    ): Int
    external fun phoneLinkSendBye(link: Long, forget: Boolean): Int
    external fun phoneLinkReopen(link: Long): Int
    external fun phoneLinkNextEvent(link: Long, now: Double, fields: IntArray, address: Array<String?>): Int
    external fun phoneLinkState(link: Long, numbers: LongArray, texts: Array<String?>): Int
    external fun decodeNextVideo(link: Long, decoder: Long, header: IntArray, times: DoubleArray): Int

    external fun decoderCreate(): Long
    external fun decoderDestroy(decoder: Long)
    external fun decoderStats(decoder: Long, out: LongArray): Int
    external fun decoderNextFrame(decoder: Long, size: IntArray, timestamp: DoubleArray): Long
    external fun frameCopy(frame: Long, luma: java.nio.ByteBuffer, chroma: java.nio.ByteBuffer): Int
    external fun frameRelease(frame: Long)
    external fun depthRule(out: FloatArray): Int
    external fun pictureCorrection(intr: FloatArray, drawn: FloatArray, image: FloatArray, out: FloatArray): Int
    external fun phoneLinkStage(link: Long, paired: Boolean, findingRoom: Boolean, pictures: Boolean, world: String): Int
    external fun phoneLinkLinedUp(link: Long, world: String): Boolean
    external fun phoneLinkNextSound(link: Long, format: IntArray, timestamp: DoubleArray, out: java.nio.ByteBuffer): Int

    external fun soundTrackCreate(zero: Double, rate: Int): Long
    external fun soundTrackDestroy(track: Long)
    external fun soundTrackPlace(track: Long, timestamp: Double, samples: Int, out: LongArray): Int
    external fun soundMixCreate(rate: Int, channels: Int, sources: Int): Long
    external fun soundMixDestroy(mix: Long)
    external fun soundMixAdd(mix: Long, source: Int, samples: ShortArray, frames: Int, channels: Int): Int
    external fun soundMixTake(mix: Long, all: Boolean, out: ShortArray, capacity: Int, position: LongArray): Int
}
