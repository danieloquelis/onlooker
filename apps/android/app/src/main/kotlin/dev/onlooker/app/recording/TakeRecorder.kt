package dev.onlooker.app.recording

import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaFormat
import android.opengl.EGL14
import android.opengl.EGLConfig
import android.opengl.EGLContext
import android.opengl.EGLDisplay
import android.opengl.EGLExt
import android.opengl.EGLSurface
import android.opengl.GLES20
import android.os.Handler
import android.os.HandlerThread
import android.util.Log
import android.view.Surface
import androidx.annotation.OptIn
import androidx.media3.common.C
import androidx.media3.common.Format
import androidx.media3.common.util.UnstableApi
import androidx.media3.muxer.BufferInfo
import androidx.media3.muxer.FragmentedMp4Muxer
import java.io.File
import java.io.FileOutputStream
import java.nio.ByteOrder
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger
import kotlin.math.min
import kotlin.math.roundToInt

/** How much room a take's video gets. */
enum class Quality { STANDARD, HIGH }

/**
 * Records one take: the finished pictures, and the mixed sound if there is
 * any, into `file` as an MP4 written in fragments. Each fragment is on the
 * disk as soon as it is whole, so the file plays up to its last fragment
 * even if the app is killed.
 *
 * Three kinds of thread meet here:
 * - The drawing thread calls `picture` and `contextLost`. It draws each
 *   picture upright into the video encoder's surface and does nothing else.
 * - A thread of the recorder's own takes what the encoders give, writes the
 *   file, and feeds the sound encoder.
 * - Any thread may call `soundFormat`, `samples` and `finish`, and read
 *   `zero`, `dropped` and `written`.
 *
 * The first picture gives the file its zero and its size. A recorder
 * records one take; `finish` must be called to end it, also when no picture
 * came.
 */
@OptIn(UnstableApi::class)
class TakeRecorder(private val file: File, private val quality: Quality = Quality.STANDARD) : PictureSink, MixedSound {

    /** The first picture's time on the phone's clock, seconds; null until it comes. */
    @Volatile var zero: Double? = null
        private set

    /** Pictures that did not get into the file: not later than the one before, or refused by the encoder. */
    val dropped: Int get() = droppedCount.get()

    /** Pictures handed to the encoder. */
    val written: Int get() = writtenCount.get()

    private val droppedCount = AtomicInteger()
    private val writtenCount = AtomicInteger()

    private val thread = HandlerThread("take recorder").apply { start() }
    private val worker = Handler(thread.looper)

    @Volatile private var soundRate = 0
    @Volatile private var soundChannels = 0

    // Between the drawing thread and `finish`. Everything down to `complained`
    // is read and written with this held.
    private val lock = Any()
    private var stopped = false
    private var refused = false
    private var video: MediaCodec? = null
    private var input: Surface? = null
    private var display: EGLDisplay = EGL14.EGL_NO_DISPLAY
    private var context: EGLContext = EGL14.EGL_NO_CONTEXT
    private var surface: EGLSurface = EGL14.EGL_NO_SURFACE
    private var outWidth = 0
    private var outHeight = 0
    private var outTurned = false
    private var last = Double.NEGATIVE_INFINITY
    private var complained = false

    // The recorder's own thread only.
    private var begun = false
    private var released = false
    private var muxer: FragmentedMp4Muxer? = null
    private var stream: FileOutputStream? = null
    private var videoTrack = -1
    private var soundTrack = -1
    private var sound: MediaCodec? = null
    private var soundEnding = false
    private var videoDone = false
    private var soundDone = false
    private val freeInputs = ArrayDeque<Int>()
    private val pending = ArrayDeque<Chunk>()
    private var soundNext = 0L

    // Written on the recorder's thread, read by `finish`.
    @Volatile private var samplesWritten = 0
    @Volatile private var quit = false
    private val drained = CountDownLatch(1)
    private var result: File? = null

    private class Chunk(val position: Long, val samples: ShortArray, val frames: Int) {
        var done = 0
    }

    /**
     * Says that mixed sound will come, and how: samples a second and
     * channels. Call before the first picture. Without it the file has no
     * sound.
     */
    fun soundFormat(rate: Int, channels: Int) {
        soundRate = rate
        soundChannels = channels
    }

    override fun picture(texture: Int, width: Int, height: Int, upright: FloatArray, turned: Boolean, time: Double) {
        synchronized(lock) {
            if (stopped) return
            if (time <= last || refused) {
                droppedCount.incrementAndGet()
                return
            }
            try {
                if (video == null) start(width, height, turned, time)
                draw(texture, width, height, upright, turned, time)
                last = time
                writtenCount.incrementAndGet()
            } catch (e: Exception) {
                droppedCount.incrementAndGet()
                if (!complained) {
                    complained = true
                    Log.w(TAG, "a picture was not recorded", e)
                }
            }
        }
    }

    override fun contextLost() {
        synchronized(lock) { releaseSurface() }
        UprightDrawing.forget()
    }

    override fun samples(position: Long, samples: ShortArray, frames: Int) {
        val channels = soundChannels
        if (channels <= 0 || quit) return
        // The caller may fill its array again as soon as this returns.
        val chunk = Chunk(position, samples.copyOf(frames * channels), frames)
        worker.post {
            if (!soundDone) {
                pending.addLast(chunk)
                feed()
            }
        }
    }

    /**
     * Ends the take: lets both encoders give what they still hold, closes
     * the file and gives it. Null, and no file, if no picture got into it.
     * Waits for the recorder's thread, FINISH_WAIT_MS at most for each of
     * the two steps.
     */
    fun finish(): File? {
        val codec = synchronized(lock) {
            if (stopped) return result
            stopped = true
            releaseSurface()
            video
        }
        if (codec != null) {
            try {
                codec.signalEndOfInputStream()
            } catch (e: Exception) {
                worker.post { videoEnded() }
            }
            worker.post { endSound() }
            drained.await(FINISH_WAIT_MS, TimeUnit.MILLISECONDS)
        }
        val closed = CountDownLatch(1)
        worker.post {
            close()
            closed.countDown()
        }
        closed.await(FINISH_WAIT_MS, TimeUnit.MILLISECONDS)
        quit = true
        thread.quitSafely()
        val whole = if (samplesWritten > 0 && file.exists()) file else null
        synchronized(lock) { result = whole }
        return whole
    }

    // ---- The drawing thread ----

    /** Makes the video encoder for the first picture. The file is opened when the encoder says its format. */
    private fun start(width: Int, height: Int, turned: Boolean, time: Double) {
        outWidth = even(if (turned) height else width)
        outHeight = even(if (turned) width else height)
        outTurned = turned
        val format = MediaFormat.createVideoFormat(VIDEO_TYPE, outWidth, outHeight).apply {
            setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface)
            setInteger(MediaFormat.KEY_BIT_RATE, if (quality == Quality.HIGH) HIGH_BIT_RATE else STANDARD_BIT_RATE)
            setInteger(MediaFormat.KEY_FRAME_RATE, FRAMES_A_SECOND)
            setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, KEY_FRAME_SECONDS)
            // The pictures are sRGB; the encoder writes them as BT.709 video.
            setInteger(MediaFormat.KEY_COLOR_STANDARD, MediaFormat.COLOR_STANDARD_BT709)
            setInteger(MediaFormat.KEY_COLOR_RANGE, MediaFormat.COLOR_RANGE_LIMITED)
            setInteger(MediaFormat.KEY_COLOR_TRANSFER, MediaFormat.COLOR_TRANSFER_SDR_VIDEO)
        }
        var codec: MediaCodec? = null
        try {
            codec = MediaCodec.createEncoderByType(VIDEO_TYPE)
            codec.setCallback(videoEvents, worker)
            codec.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
            input = codec.createInputSurface()
            codec.start()
        } catch (e: Exception) {
            // Without an encoder there is no take: every picture counts as dropped.
            refused = true
            input?.release()
            input = null
            codec?.release()
            throw e
        }
        video = codec
        zero = time
    }

    private fun draw(texture: Int, width: Int, height: Int, upright: FloatArray, turned: Boolean, time: Double) {
        val start = zero ?: return
        val nowDisplay = EGL14.eglGetCurrentDisplay()
        val nowContext = EGL14.eglGetCurrentContext()
        if (surface != EGL14.EGL_NO_SURFACE && (nowDisplay != display || nowContext != context)) releaseSurface()
        if (surface == EGL14.EGL_NO_SURFACE) {
            val config = checkNotNull(recordable(nowDisplay, nowContext)) { "no configuration an encoder can take" }
            val made = EGL14.eglCreateWindowSurface(nowDisplay, config, input, intArrayOf(EGL14.EGL_NONE), 0)
            check(made != null && made != EGL14.EGL_NO_SURFACE) { "eglCreateWindowSurface: ${EGL14.eglGetError()}" }
            surface = made
            display = nowDisplay
            context = nowContext
        }
        val screenDraw = EGL14.eglGetCurrentSurface(EGL14.EGL_DRAW)
        val screenRead = EGL14.eglGetCurrentSurface(EGL14.EGL_READ)
        check(EGL14.eglMakeCurrent(display, surface, surface, context)) { "eglMakeCurrent: ${EGL14.eglGetError()}" }
        try {
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
            if (turned == outTurned) {
                GLES20.glViewport(0, 0, outWidth, outHeight)
            } else {
                // The phone was turned during the take. The file keeps its
                // size, and the picture goes whole into its middle.
                val uprightWidth = if (turned) height else width
                val uprightHeight = if (turned) width else height
                val scale = min(outWidth.toFloat() / uprightWidth, outHeight.toFloat() / uprightHeight)
                val w = (uprightWidth * scale).roundToInt()
                val h = (uprightHeight * scale).roundToInt()
                GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT)
                GLES20.glViewport((outWidth - w) / 2, (outHeight - h) / 2, w, h)
            }
            UprightDrawing.draw(texture, upright, fromTop = false)
            EGLExt.eglPresentationTimeANDROID(display, surface, ((time - start) * NANOS).toLong())
            if (!EGL14.eglSwapBuffers(display, surface)) {
                val code = EGL14.eglGetError()
                // Made again at the next picture.
                releaseSurface()
                error("eglSwapBuffers: $code")
            }
        } finally {
            EGL14.eglMakeCurrent(display, screenDraw, screenRead, context)
        }
    }

    /** Call with `lock` held. The surface is not current on any thread then. */
    private fun releaseSurface() {
        if (surface != EGL14.EGL_NO_SURFACE) {
            // Fails harmlessly if the display has been shut down already.
            EGL14.eglDestroySurface(display, surface)
            surface = EGL14.EGL_NO_SURFACE
        }
    }

    /**
     * A configuration a video encoder's surface can have, with the same
     * colour, depth and stencil sizes as the drawing thread's own, so that
     * its context can draw into it.
     */
    private fun recordable(display: EGLDisplay, context: EGLContext): EGLConfig? {
        val sizes = SCREEN_SIZES.copyOf()
        val count = IntArray(1)
        val id = IntArray(1)
        val own = arrayOfNulls<EGLConfig>(1)
        if (EGL14.eglQueryContext(display, context, EGL14.EGL_CONFIG_ID, id, 0) &&
            EGL14.eglChooseConfig(
                display, intArrayOf(EGL14.EGL_CONFIG_ID, id[0], EGL14.EGL_NONE), 0, own, 0, 1, count, 0,
            ) && count[0] > 0
        ) {
            val value = IntArray(1)
            // The context's own configuration, if an encoder takes it: no other is sure to match.
            if (EGL14.eglGetConfigAttrib(display, own[0], EGLExt.EGL_RECORDABLE_ANDROID, value, 0) && value[0] == 1)
                return own[0]
            for ((i, name) in SIZE_NAMES.withIndex()) {
                if (EGL14.eglGetConfigAttrib(display, own[0], name, value, 0)) sizes[i] = value[0]
            }
        }
        val wanted = (
            SIZE_NAMES.indices.flatMap { listOf(SIZE_NAMES[it], sizes[it]) } + listOf(
                EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT,
                EGL14.EGL_SURFACE_TYPE, EGL14.EGL_WINDOW_BIT,
                EGLExt.EGL_RECORDABLE_ANDROID, 1,
                EGL14.EGL_NONE,
            )
        ).toIntArray()
        if (!EGL14.eglChooseConfig(display, wanted, 0, null, 0, 0, count, 0) || count[0] == 0) return null
        val found = arrayOfNulls<EGLConfig>(count[0])
        if (!EGL14.eglChooseConfig(display, wanted, 0, found, 0, found.size, count, 0)) return null
        // The sizes asked for are the least ones: the same ones are better.
        val value = IntArray(1)
        val same = found.take(count[0]).filterNotNull().firstOrNull { config ->
            SIZE_NAMES.withIndex().all { (i, name) ->
                EGL14.eglGetConfigAttrib(display, config, name, value, 0) && value[0] == sizes[i]
            }
        }
        return same ?: found[0]
    }

    // ---- The recorder's own thread ----

    private val videoEvents = object : MediaCodec.Callback() {
        override fun onInputBufferAvailable(codec: MediaCodec, index: Int) {}

        override fun onOutputFormatChanged(codec: MediaCodec, format: MediaFormat) {
            if (!begun && !released) begin(format)
        }

        override fun onOutputBufferAvailable(codec: MediaCodec, index: Int, info: MediaCodec.BufferInfo) {
            if (released) return
            try {
                val buffer = codec.getOutputBuffer(index)
                if (buffer != null) write(videoTrack, buffer, info, info.flags and MediaCodec.BUFFER_FLAG_KEY_FRAME != 0)
                codec.releaseOutputBuffer(index, false)
            } catch (e: IllegalStateException) {
                Log.w(TAG, "the video encoder stopped", e)
                videoEnded()
            }
            if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) videoEnded()
        }

        override fun onError(codec: MediaCodec, e: MediaCodec.CodecException) {
            Log.w(TAG, "the video encoder stopped", e)
            videoEnded()
        }
    }

    private val soundEvents = object : MediaCodec.Callback() {
        override fun onInputBufferAvailable(codec: MediaCodec, index: Int) {
            if (codec !== sound) return
            freeInputs.addLast(index)
            feed()
        }

        override fun onOutputFormatChanged(codec: MediaCodec, format: MediaFormat) {}

        override fun onOutputBufferAvailable(codec: MediaCodec, index: Int, info: MediaCodec.BufferInfo) {
            if (codec !== sound) return
            try {
                val buffer = codec.getOutputBuffer(index)
                // Every AAC packet can be played from.
                if (buffer != null) write(soundTrack, buffer, info, true)
                codec.releaseOutputBuffer(index, false)
            } catch (e: IllegalStateException) {
                dropSound(e)
                return
            }
            if (info.flags and MediaCodec.BUFFER_FLAG_END_OF_STREAM != 0) soundEnded()
        }

        override fun onError(codec: MediaCodec, e: MediaCodec.CodecException) {
            if (codec === sound) dropSound(e)
        }
    }

    /**
     * Opens the file once the video encoder has said its format. The
     * muxer takes no track after its first sample, so the sound's track is
     * added here too, before any sound is encoded.
     */
    private fun begin(format: MediaFormat) {
        begun = true
        val soundFormat = startSound()
        try {
            file.parentFile?.mkdirs()
            // Not buffered: a fragment is the system's as soon as the muxer writes it.
            val out = FileOutputStream(file)
            stream = out
            val made = FragmentedMp4Muxer.Builder(out)
                .setFragmentDurationMs((FRAGMENT_SECONDS * 1000).toLong())
                // The encoders take their buffers back after each sample.
                .setSampleCopyingEnabled(true)
                .build()
            videoTrack = made.addTrack(videoFormat(format))
            if (soundFormat != null) {
                try {
                    soundTrack = made.addTrack(soundFormat)
                } catch (e: Exception) {
                    dropSound(e)
                }
            }
            muxer = made
        } catch (e: Exception) {
            Log.w(TAG, "the file could not be opened", e)
            muxer = null
        }
        if (sound == null) {
            // No sound in this file: what was sent is let go, and so is what comes.
            pending.clear()
            soundDone = true
        }
        feed()
    }

    private fun videoFormat(format: MediaFormat): Format =
        Format.Builder()
            .setSampleMimeType(VIDEO_TYPE)
            .setWidth(format.getInteger(MediaFormat.KEY_WIDTH))
            .setHeight(format.getInteger(MediaFormat.KEY_HEIGHT))
            .setFrameRate(FRAMES_A_SECOND.toFloat())
            .setInitializationData(
                listOf("csd-0", "csd-1", "csd-2").mapNotNull { key ->
                    format.getByteBuffer(key)?.let { data ->
                        ByteArray(data.remaining()).also { data.duplicate().get(it) }
                    }
                },
            )
            .build()

    /**
     * Makes the sound encoder, if sound was announced, and gives its
     * track's format; null means the file gets no sound.
     */
    private fun startSound(): Format? {
        val rate = soundRate
        val channels = soundChannels
        if (rate <= 0 || channels <= 0) return null
        val rateIndex = AAC_RATES.indexOf(rate)
        if (rateIndex < 0 || channels > AAC_CHANNELS_MOST) {
            Log.w(TAG, "no sound: AAC does not take $rate Hz with $channels channels")
            return null
        }
        val bitRate = SOUND_BIT_RATE_A_CHANNEL * channels
        var codec: MediaCodec? = null
        try {
            codec = MediaCodec.createEncoderByType(SOUND_TYPE)
            codec.setCallback(soundEvents, worker)
            codec.configure(
                MediaFormat.createAudioFormat(SOUND_TYPE, rate, channels).apply {
                    setInteger(MediaFormat.KEY_AAC_PROFILE, MediaCodecInfo.CodecProfileLevel.AACObjectLC)
                    setInteger(MediaFormat.KEY_BIT_RATE, bitRate)
                },
                null, null, MediaCodec.CONFIGURE_FLAG_ENCODE,
            )
            codec.start()
        } catch (e: Exception) {
            Log.w(TAG, "no sound: the encoder did not start", e)
            codec?.release()
            return null
        }
        sound = codec
        // The encoder says its format only after its first samples, which
        // is too late for the muxer. AAC-LC's two bytes of set-up follow
        // from the rate and the channels alone (ISO/IEC 14496-3, 1.6.2.1):
        // 5 bits object type, 4 bits rate index, 4 bits channels, 3 zero.
        val setUp = byteArrayOf(
            ((AAC_LC shl 3) or (rateIndex shr 1)).toByte(),
            (((rateIndex and 1) shl 7) or (channels shl 3)).toByte(),
        )
        return Format.Builder()
            .setSampleMimeType(SOUND_TYPE)
            .setSampleRate(rate)
            .setChannelCount(channels)
            .setAverageBitrate(bitRate)
            .setPeakBitrate(bitRate)
            .setInitializationData(listOf(setUp))
            .build()
    }

    /** Writes one encoded sample, unless it is the encoder's set-up, which the track's format carries. */
    private fun write(track: Int, buffer: java.nio.ByteBuffer, info: MediaCodec.BufferInfo, key: Boolean) {
        val to = muxer ?: return
        if (track < 0 || info.size <= 0 || info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG != 0) return
        buffer.limit(info.offset + info.size)
        buffer.position(info.offset)
        try {
            to.writeSampleData(track, buffer, BufferInfo(info.presentationTimeUs, info.size, if (key) C.BUFFER_FLAG_KEY_FRAME else 0))
            if (track == videoTrack) samplesWritten++
        } catch (e: Exception) {
            if (track == soundTrack) {
                dropSound(e)
            } else {
                // The disk is full, most likely. What is written stays.
                Log.w(TAG, "the file takes no more", e)
                closeMuxer()
            }
        }
    }

    /** Hands waiting sound to the encoder, as much as it has room for. */
    private fun feed() {
        val codec = sound ?: return
        val rate = soundRate
        val channels = soundChannels
        try {
            while (freeInputs.isNotEmpty() && pending.isNotEmpty()) {
                val chunk = pending.first()
                val index = freeInputs.removeFirst()
                val buffer = codec.getInputBuffer(index) ?: continue
                buffer.clear()
                val room = buffer.order(ByteOrder.nativeOrder()).asShortBuffer()
                val frames = min(room.remaining() / channels, chunk.frames - chunk.done)
                room.put(chunk.samples, chunk.done * channels, frames * channels)
                val position = chunk.position + chunk.done
                codec.queueInputBuffer(index, 0, frames * channels * BYTES_A_SAMPLE, position * MICROS / rate, 0)
                soundNext = position + frames
                chunk.done += frames
                if (chunk.done >= chunk.frames) pending.removeFirst()
            }
            if (soundEnding && pending.isEmpty() && freeInputs.isNotEmpty()) {
                soundEnding = false
                codec.queueInputBuffer(
                    freeInputs.removeFirst(), 0, 0, soundNext * MICROS / rate, MediaCodec.BUFFER_FLAG_END_OF_STREAM,
                )
            }
        } catch (e: Exception) {
            dropSound(e)
        }
    }

    /** The take is ending: after the sound that waits, the encoder is told so. */
    private fun endSound() {
        if (sound == null) {
            soundEnded()
            return
        }
        soundEnding = true
        feed()
    }

    /** Goes on without sound. The video is not touched. */
    private fun dropSound(e: Exception) {
        Log.w(TAG, "the sound stopped", e)
        try {
            sound?.release()
        } catch (ignored: Exception) {
        }
        sound = null
        soundTrack = -1
        freeInputs.clear()
        pending.clear()
        soundEnded()
    }

    private fun videoEnded() {
        videoDone = true
        if (soundDone) drained.countDown()
    }

    private fun soundEnded() {
        soundDone = true
        if (videoDone) drained.countDown()
    }

    private fun closeMuxer() {
        try {
            muxer?.close()
        } catch (e: Exception) {
            Log.w(TAG, "the file did not close cleanly", e)
        }
        muxer = null
        try {
            stream?.close()
        } catch (ignored: Exception) {
        }
        stream = null
    }

    /** Closes the file and lets the encoders go. A file with no picture in it is deleted. */
    private fun close() {
        released = true
        closeMuxer()
        for (codec in listOfNotNull(sound, synchronized(lock) { video })) {
            try {
                codec.release()
            } catch (ignored: Exception) {
            }
        }
        sound = null
        synchronized(lock) {
            video = null
            input?.release()
            input = null
        }
        pending.clear()
        if (samplesWritten == 0) file.delete()
    }

    private companion object {
        const val TAG = "TakeRecorder"

        const val VIDEO_TYPE = "video/hevc"
        const val SOUND_TYPE = "audio/mp4a-latm"

        /** The video's bits a second at HIGH. The iPhone app's number. */
        const val HIGH_BIT_RATE = 20_000_000

        /**
         * The video's bits a second at STANDARD. MediaCodec does not choose
         * one by itself. Chosen, not measured.
         */
        const val STANDARD_BIT_RATE = 10_000_000

        /** The sound's bits a second for each channel. Chosen, not measured. */
        const val SOUND_BIT_RATE_A_CHANNEL = 96_000

        /** What the encoder is told to expect; the pictures carry their own times. */
        const val FRAMES_A_SECOND = 30

        /** From one key frame to the next, seconds. A fragment starts at a key frame. */
        const val KEY_FRAME_SECONDS = 1

        /** A fragment's length, seconds. The iPhone app's number. */
        const val FRAGMENT_SECONDS = 1.0

        /**
         * How long `finish` waits for the encoders to give their last
         * samples, and then for the file to close, milliseconds. Chosen,
         * not measured.
         */
        const val FINISH_WAIT_MS = 2000L

        const val NANOS = 1e9
        const val MICROS = 1_000_000L

        /** Sound samples are 16 bits (MixedSound). */
        const val BYTES_A_SAMPLE = 2

        /** AAC's object type for AAC-LC, and its table of rates by index (ISO/IEC 14496-3, 1.6). */
        const val AAC_LC = 2
        val AAC_RATES = listOf(96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350)

        /** The sound is one channel or two. */
        const val AAC_CHANNELS_MOST = 2

        /** The sizes that make two EGL configurations fit one context. */
        val SIZE_NAMES = intArrayOf(
            EGL14.EGL_RED_SIZE, EGL14.EGL_GREEN_SIZE, EGL14.EGL_BLUE_SIZE,
            EGL14.EGL_ALPHA_SIZE, EGL14.EGL_DEPTH_SIZE, EGL14.EGL_STENCIL_SIZE,
        )

        /** Those sizes as GLSurfaceView asks for them, used if the context does not say its own. */
        val SCREEN_SIZES = intArrayOf(8, 8, 8, 0, 16, 0)

        /** Encoders take even sizes only. */
        fun even(size: Int): Int = size / 2 * 2
    }
}
