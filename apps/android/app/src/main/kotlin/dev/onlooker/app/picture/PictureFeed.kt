package dev.onlooker.app.picture

import dev.onlooker.app.core.PhoneLink
import dev.onlooker.app.core.VideoDecoder
import java.nio.ByteBuffer
import java.util.concurrent.atomic.AtomicLong
import kotlin.math.abs

/**
 * One decoded picture from the headset, copied out of the decoder: the
 * whole frame, twice the picture's height, colour on top and alpha below.
 */
class Picture(val width: Int, val height: Int) {
    val luma: ByteBuffer = ByteBuffer.allocateDirect(width * height)
    val chroma: ByteBuffer = ByteBuffer.allocateDirect(width * (height / 2))
    /** The moment the picture stands for, phone clock, seconds. */
    var time = 0.0
    /** The time of the phone's pose it was drawn from; 0: not said. */
    var poseTime = 0.0
    /** The frame carries its content's distances (PROTOCOL.md, "Distances"). */
    var distances = false
    /**
     * How far the wearer's head is from the lens, along the way the lens
     * looks, metres: measured as the content's distances are. 0: the
     * headset did not say, or the head is not in front of the lens
     * (PhoneLink.Wearer).
     */
    var wearerMetres = 0f
}

/**
 * Takes the headset's video from the link, decodes it on a thread of its
 * own, and keeps the newest pictures until the drawing thread takes them.
 * Every packet is decoded, since each frame builds on the one before; it
 * is decoded pictures that are passed over when the drawing thread is
 * behind. Call close before the link is closed.
 */
class PictureFeed(private val link: PhoneLink) : AutoCloseable {
    /** Pictures decoded. */
    val decoded = AtomicLong()
    /** Pictures passed over because more than PICTURES_HELD were waiting. */
    val passedOver = AtomicLong()

    /**
     * Takes each sound packet of the headset's, on the feed's thread: its
     * format and time, and its samples in a buffer that is used again for
     * the next packet. Null: the packets are taken and dropped.
     */
    @Volatile var onSound: ((PhoneLink.Sound, ByteBuffer) -> Unit)? = null
    private val sound: ByteBuffer = ByteBuffer.allocateDirect(SOUND_BYTES).order(java.nio.ByteOrder.LITTLE_ENDIAN)

    /** Wearer packets taken (PhoneLink.nextWearer), and the last one's distance along the lens's look, metres. */
    val wearers = AtomicLong()
    @Volatile var lastWearer = 0f
    // The newest wearer packets, each one's time and distance, until their
    // pictures are decoded. The feed's thread's own.
    private val wearerAt = ArrayDeque<Pair<Double, Float>>()
    // The last picture whose packet put the head in front of the lens: its
    // time and that distance (WEARER_HELD). The feed's thread's own.
    private var heldAt = Double.NaN
    private var heldMetres = 0f

    private val lock = Any()
    private val waiting = ArrayDeque<Picture>()
    private val spare = ArrayList<Picture>()
    @Volatile private var running = true
    private val thread = Thread(::work, "onlooker-pictures").apply { start() }

    /** The pictures waiting, oldest first. Each goes back with `hold` or `done`. */
    fun take(): List<Picture> = synchronized(lock) {
        val all = waiting.toList()
        waiting.clear()
        all
    }

    /** Pictures whose camera image has not come yet: they wait on, before any newer one. */
    fun hold(pictures: List<Picture>) = synchronized(lock) {
        waiting.addAll(0, pictures)
        trim()
    }

    /** A picture that is finished with: its memory is used again. */
    fun done(picture: Picture) = synchronized(lock) {
        if (spare.size < PICTURES_HELD + 2) spare.add(picture)
    }

    private fun trim() {
        while (waiting.size > PICTURES_HELD) {
            spare.add(waiting.removeFirst())
            passedOver.incrementAndGet()
        }
    }

    private fun work() {
        val decoder = VideoDecoder()
        while (running) {
            var heard = false
            while (true) {
                sound.clear()
                val block = link.nextSound(sound) ?: break
                heard = true
                sound.limit(block.frames * block.channels * 2)
                onSound?.invoke(block, sound)
            }
            val packet = link.decodeNextVideo(decoder)
            // After the packet, not before: a picture's place is on the
            // connection before the picture, so it is there by now.
            while (true) {
                val wearer = link.nextWearer() ?: break
                wearerAt.addLast(wearer.timestamp to wearer.metres)
                if (wearerAt.size > WEARERS_HELD) wearerAt.removeFirst()
                wearers.incrementAndGet()
                lastWearer = wearer.metres
            }
            if (packet == null) {
                if (!heard) Thread.sleep(IDLE_MS)
                continue
            }
            while (true) {
                val frame = decoder.nextFrame() ?: break
                frame.use {
                    var picture = synchronized(lock) { spare.removeLastOrNull() }
                    if (picture == null || picture.width != it.width || picture.height != it.height)
                        picture = Picture(it.width, it.height)
                    if (it.copyTo(picture.luma, picture.chroma)) {
                        picture.time = it.timestamp
                        // The decoder gives a packet's own frame back, so
                        // the pose time of the packet is this frame's.
                        picture.poseTime = if (it.timestamp == packet.timestamp) packet.poseTime else 0.0
                        // As the frame's own packet said.
                        picture.distances = it.distances
                        val stamp = it.timestamp
                        val told = wearerAt.firstOrNull { w -> abs(w.first - stamp) < WEARER_SAME }?.second ?: 0f
                        if (told > 0f) {
                            heldAt = stamp
                            heldMetres = told
                        }
                        // A picture with no distance of its own takes the last one, while that is fresh.
                        picture.wearerMetres = if (told > 0f) told else if (abs(stamp - heldAt) <= WEARER_HELD) heldMetres else 0f
                        decoded.incrementAndGet()
                        synchronized(lock) {
                            waiting.addLast(picture)
                            trim()
                        }
                    }
                }
            }
        }
        decoder.close()
    }

    override fun close() {
        running = false
        thread.join()
    }

    companion object {
        /**
         * At most this many pictures wait for their camera image or for the
         * drawing thread; with more, the oldest is passed over. A picture
         * can get here before its camera image does, so one or two wait at
         * a time. The iPhone app's number.
         */
        const val PICTURES_HELD = 4

        /**
         * Room for one sound packet's samples, bytes. A packet has 512
         * samples for each of two channels (PROTOCOL.md, "Sound"): 2048
         * bytes. A larger one is lost.
         */
        private const val SOUND_BYTES = 1 shl 16

        /** Wearer packets kept for their pictures: two seconds of them, far longer than a picture takes to come. */
        private const val WEARERS_HELD = 64

        /**
         * A wearer packet is a picture's if their times are this near,
         * seconds. They are the same number on the headset; the picture's
         * goes through the encoder in whole microseconds and comes back
         * equal to within one (PROTOCOL.md, "The timestamp and the pose
         * age"). Chosen: ten of those, and pictures are 33 ms apart.
         */
        private const val WEARER_SAME = 0.00001

        /**
         * A picture whose packet is missing, or puts the head behind the
         * lens, takes the distance of the last picture that had one, if
         * that picture is no older than this, seconds. Chosen: a walking
         * wearer moves about 0.3 m in it, and without it the people drop
         * behind the content for that picture.
         */
        private const val WEARER_HELD = 0.25

        /** How long the thread rests when the link has no packet, milliseconds. */
        private const val IDLE_MS = 2L
    }
}
