package dev.onlooker.app.session

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import dev.onlooker.app.core.OnlookerCore
import dev.onlooker.app.core.PhoneLink
import dev.onlooker.app.media.MediaItem
import dev.onlooker.app.media.MediaLibrary
import dev.onlooker.app.pairing.PairingSession
import dev.onlooker.app.pairing.PhoneProfile
import dev.onlooker.app.picture.PeopleInFront
import dev.onlooker.app.recording.PhotoTaker
import dev.onlooker.app.recording.PictureSink
import dev.onlooker.app.recording.PictureSinks
import dev.onlooker.app.recording.Quality
import dev.onlooker.app.recording.TakeRecorder
import dev.onlooker.app.sound.PhoneMicrophone
import dev.onlooker.app.sound.SoundSources
import dev.onlooker.app.sound.TakeSound
import dev.onlooker.app.tracking.CameraFrame
import dev.onlooker.app.tracking.PhoneClock
import dev.onlooker.app.tracking.TrackerView
import java.io.File
import kotlin.concurrent.thread

/**
 * One run of the app: the pairing and its link, the sound, photos and
 * recordings, and the take log. It lives as long as the process, apart
 * from the screen, so the app can go to the back and come to the front
 * with its pairing kept.
 *
 * `frame` and `sinks` are used on the tracker's drawing thread. The rest
 * is called on the main thread.
 */
class LiveSession(context: Context, private val kept: Kept) : AutoCloseable {
    private val app = context.applicationContext
    private val main = Handler(Looper.getMainLooper())

    val log: TakeLog? = app.getExternalFilesDir("Logs")?.let { TakeLog.open(it, PhoneClock::now) }
    val profile: PhoneProfile? = PhoneProfile.of(Build.MODEL)
    val pairing = PairingSession(profile, kept.key, log)
    val library = MediaLibrary(app)

    /** Where the tracker hands each finished picture. */
    val sinks = PictureSinks()
    private val photos = PhotoTaker().also { sinks.photos = it }

    /** The drawing thread's counts of the pictures, for the take log; null: no tracker yet. Set by the activity. */
    @Volatile var pictureCounts: TrackerView.Counts? = null

    /** The headset's pictures as shown, for the top bar. */
    val shown = ShownPictures()

    private val cameraHint = CameraHint()
    val pairAgain = PairAgain()

    /** What the screen shows of the session. Made anew at each tick. */
    class Status(
        val stage: PhoneLink.Stage,
        val link: PhoneLink.State,
        val picturesASecond: Int,
        val delayMs: Int,
        val cameraCantSee: Boolean,
        /** The tracker has corrected its map since the headset lined up. */
        val lostPlace: Boolean,
        val recording: Boolean,
        val recordingSeconds: Int,
        val dropped: Int,
    )

    // ---- sound

    var sources: SoundSources = kept.sound?.let { name -> SoundSources.entries.firstOrNull { it.name == name } }
        ?: SoundSources.BOTH
        private set

    private class Format(val rate: Int, val channels: Int)

    @Volatile private var headsetFormat: Format? = null
    @Volatile private var microphoneFormat: Format? = null
    @Volatile private var takeSound: TakeSound? = null
    @Volatile private var takesHeadset = sources.headset

    private val microphone = PhoneMicrophone(app) { timestamp, rate, channels, samples, frames ->
        val format = microphoneFormat
        if (format == null || format.rate != rate || format.channels != channels) {
            microphoneFormat = Format(rate, channels)
            log?.writeAt("microphoneFormat", timestamp, "rate" to rate, "channels" to channels, "samples" to frames)
        }
        takeSound?.microphone(timestamp, rate, channels, samples, frames)
    }

    val microphoneAllowed: Boolean
        get() = app.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED

    /** The person's choice in Settings. For the headset and the microphone at once; for a file from the next recording. */
    fun choose(sources: SoundSources) {
        this.sources = sources
        kept.sound = sources.name
        applySound()
    }

    private fun applySound() {
        takesHeadset = sources.headset
        if (!sources.headset) headsetFormat = null
        pairing.takeSound(sources.headset)
        val listen = inFront && sources.phone && microphoneAllowed
        if (listen && !microphone.listening) {
            val on = microphone.start()
            log?.write("microphone", "on" to on)
        } else if (!listen && microphone.listening) {
            microphone.stop()
            microphoneFormat = null
            log?.write("microphone", "on" to false)
        }
        log?.write("sound", "sources" to sources.name.lowercase(), "microphoneAllowed" to microphoneAllowed)
    }

    // ---- recording

    var quality: Quality = kept.quality?.let { name -> Quality.entries.firstOrNull { it.name == name } } ?: Quality.STANDARD
        private set

    fun choose(quality: Quality) {
        this.quality = quality
        kept.quality = quality.name
    }

    private class Take(val recorder: TakeRecorder, val sound: TakeSound?, val startedAt: Double) : PictureSink {
        @Volatile private var started = false

        override fun picture(texture: Int, width: Int, height: Int, upright: FloatArray, turned: Boolean, time: Double) {
            recorder.picture(texture, width, height, upright, turned, time)
            // The first picture is the file's zero: the sound held until now goes in from there.
            if (!started) recorder.zero?.let {
                started = true
                sound?.start(it)
            }
        }

        override fun contextLost() = recorder.contextLost()
    }

    private var take: Take? = null
    val recording: Boolean get() = take != null

    fun startRecording() {
        if (take != null) return
        val file = library.newVideoFile()
        val recorder = TakeRecorder(file, quality)
        val phone = sources.phone && microphone.listening
        // The file's sound is as the headset's, if that is known; else as the microphone's.
        val format = (if (sources.headset) headsetFormat else null) ?: (if (phone) microphoneFormat else null)
        var sound: TakeSound? = null
        if (format != null) {
            recorder.soundFormat(format.rate, format.channels)
            sound = TakeSound(format.rate, format.channels, sources.headset, phone, recorder)
        }
        val made = Take(recorder, sound, PhoneClock.now())
        take = made
        takeSound = sound
        sinks.recorder = made
        log?.write(
            "record", "file" to file.name, "soundRate" to (format?.rate ?: 0), "soundChannels" to (format?.channels ?: 0),
            "sources" to sources.name.lowercase(), "microphone" to phone,
        )
    }

    /** Ends the recording. `done` gets the file's item on the main thread; null if no picture was written. */
    fun stopRecording(done: (MediaItem?) -> Unit) {
        val ended = take ?: return done(null)
        take = null
        sinks.recorder = null
        takeSound = null
        thread(name = "onlooker-take-end") {
            ended.sound?.finish()
            val s = ended.sound
            log?.write(
                "recordEnd", "dropped" to ended.recorder.dropped, "pictures" to ended.recorder.written,
                "soundSamples" to (s?.written ?: 0L),
                "soundBreaks" to (s?.headsetCounts?.breaks ?: 0L), "soundSilence" to (s?.headsetCounts?.silence ?: 0L),
                "soundSkipped" to (s?.headsetCounts?.skipped ?: 0L), "soundLate" to (s?.headsetCounts?.late ?: 0L),
                "microphoneBreaks" to (s?.phoneCounts?.breaks ?: 0L), "microphoneSilence" to (s?.phoneCounts?.silence ?: 0L),
                "microphoneSkipped" to (s?.phoneCounts?.skipped ?: 0L), "microphoneLate" to (s?.phoneCounts?.late ?: 0L),
            )
            val file: File? = ended.recorder.finish()
            main.post { done(file?.let { MediaItem(it, true, it.lastModified()) }) }
        }
    }

    /** The next finished picture, as a photo. `done` on the main thread; null if none came. */
    fun takePhoto(done: (MediaItem?) -> Unit) {
        val file = library.newPhotoFile()
        photos.take(file) { saved ->
            log?.write("photo", "file" to (saved?.name ?: "none"))
            done(saved?.let { MediaItem(it, false, it.lastModified()) })
        }
    }

    // ---- the screen coming and going

    private var inFront = false
    private var wasBehind = false

    /** The screen is in front. */
    fun front() {
        inFront = true
        if (wasBehind) pairing.returned()
        wasBehind = false
        applySound()
    }

    /** The screen has gone to the back: a recording ends, and the headset is told the phone is away. */
    fun behind(done: (MediaItem?) -> Unit) {
        inFront = false
        wasBehind = true
        if (recording) stopRecording(done)
        applySound()
        pairing.sayGoodbye()
    }

    /** One camera frame, on the tracker's thread. True if it is a key frame. */
    fun frame(f: CameraFrame): Boolean = pairing.frame(f)

    // ---- the state, asked for by the screen

    private var jumpsWhenLined = 0
    private var wasPaired = false
    private var lastStage: PhoneLink.Stage? = null
    private var lastLink = ""
    private var lastCounts = Double.NEGATIVE_INFINITY
    private var dismissedAt: Pair<Int, Float>? = null

    /** True once if a headset has just read the code: the tracker must start again with a clean map. */
    fun cleanMapAsked(): Boolean = pairing.cleanMapAsked()

    /** The person asked to pair again: the code comes up. */
    fun askToPairAgain() {
        val state = pairing.state()
        pairAgain.ask(if (state.pairingKnown) state.pairings else null)
        log?.write("pairAgain")
    }

    /** The person closed the notice that the tracker has shifted. It comes back if it shifts more. */
    fun dismissLostPlace() {
        dismissedAt = pairing.jumps to pairing.shift
    }

    /**
     * Where everything stands at `now`. `shownAt`: when the tracker last
     * showed a picture of the headset's. Call after `cleanMapAsked`.
     */
    fun status(now: Double, shownAt: Double): Status {
        val link = pairing.state()
        val pictures = now - shownAt < PICTURE_TIMEOUT
        val stage = pairing.stage(pictures)
        if (stage != lastStage) {
            lastStage = stage
            log?.writeAt("screen", now, "shows" to stage.name.lowercase())
        }

        // The headset has just lined up, the first time or again: the
        // tracker's corrections count from here.
        val locked = link.pairingKnown && link.pairing == LOCKED
        val closed = pairAgain.tick(locked, if (link.pairingKnown) link.pairings else null, now)
        if ((pairing.paired && !wasPaired) || closed) {
            jumpsWhenLined = pairing.jumps
            pairing.clearShift()
            dismissedAt = null
        }
        wasPaired = pairing.paired
        var lostPlace = pairing.paired && !pairAgain.asked &&
            (pairing.jumps > jumpsWhenLined || pairing.shift > TrackerSteps.SHIFT_TOLD_METRES)
        dismissedAt?.let { (jumps, shift) ->
            if (pairing.jumps == jumps && pairing.shift <= shift + TrackerSteps.SHIFT_TOLD_METRES) lostPlace = false
        }

        val text = "${link.headsetKnown} ${link.videoOpen} ${link.pairingKnown} ${link.pairing} ${link.pairings} " +
            "${link.pairingWorld} ${link.drawing} ${link.lost} ${link.headsetSessions}"
        if (text != lastLink) {
            lastLink = text
            log?.writeAt(
                "link", now, "headset" to link.headsetKnown, "video" to link.videoOpen,
                "pairing" to if (!link.pairingKnown) "unknown" else PAIRING_NAMES.getOrElse(link.pairing) { "unknown" },
                "locks" to link.pairings, "pairingWorld" to link.pairingWorld.ifEmpty { "none" },
                "drawing" to when (link.drawing) { 1 -> "yes"; 0 -> "no"; else -> "unknown" },
                "hellos" to link.hellos, "pings" to link.pings, "poses" to link.posesSent,
                "packets" to link.videoPackets, "dropped" to link.videoDropped, "sound" to link.soundPackets,
                "soundDropped" to link.soundDropped, "reopened" to link.socketsReopened, "lost" to link.lost,
                "sessions" to link.headsetSessions, "unopened" to link.unopened, "oldVersion" to link.oldVersion,
                "videoRefused" to link.videoRefused,
            )
        }
        if (now - lastCounts >= REPORT_INTERVAL) {
            val c = pairing.counts
            if (lastCounts.isFinite()) log?.writeAt(
                "counts", now, "frames" to c.frames, "tracking" to c.tracking, "keyFrames" to c.keys, "sent" to c.sent,
                "epoch" to c.epoch, "jumps" to pairing.jumps, "shiftMM" to pairing.shift * 1000f,
                "pictures" to pairing.pictures.decoded.get(), "passedOver" to pairing.pictures.passedOver.get(),
                "x" to (c.position?.get(0) ?: Float.NaN), "y" to (c.position?.get(1) ?: Float.NaN),
                "z" to (c.position?.get(2) ?: Float.NaN),
                "held" to (pictureCounts?.holding ?: false), "releases" to (pictureCounts?.releases ?: 0),
                "wanderMM" to (pictureCounts?.wander ?: 0f) * 1000f,
                "wanderMostMM" to (pictureCounts?.wanderMost ?: 0f) * 1000f,
            )
            // The trial's counts (README.md, "People in front of content").
            val p = pictureCounts
            if (PeopleInFront.on && p != null && lastCounts.isFinite()) log?.writeAt(
                "people", now, "masks" to p.masks, "unmasked" to p.unmasked, "withMask" to p.withPeople,
                "withoutMask" to p.withoutPeople, "headTold" to pairing.pictures.wearers.get(),
                "headMetres" to pairing.pictures.lastWearer,
            )
            lastCounts = now
        }

        val (rate, delay) = shown.read(now)
        val current = take
        return Status(
            stage, link, rate, delay, cameraHint.cantSee(pairing.tracking, now), lostPlace,
            recording = current != null,
            recordingSeconds = current?.let { (now - it.startedAt).toInt() } ?: 0,
            dropped = current?.recorder?.dropped ?: 0,
        )
    }

    init {
        pairing.pictures.onSound = { sound, bytes ->
            if (takesHeadset) {
                val format = headsetFormat
                if (format == null || format.rate != sound.rate || format.channels != sound.channels)
                    headsetFormat = Format(sound.rate, sound.channels)
                takeSound?.headset(sound, bytes)
            }
        }
        pairing.takeSound(sources.headset)
        log?.write(
            "start", "core" to OnlookerCore.version(), "model" to Build.MODEL, "profile" to (profile != null),
        )
    }

    override fun close() {
        microphone.stop()
        pairing.close()
        log?.close()
    }

    companion object {
        /** No headset picture for this long, seconds, and the camera's own picture shows: the tracker view's rule. */
        const val PICTURE_TIMEOUT = 0.5

        /** The take log's `counts` line, seconds apart: the iPhone app's number. */
        const val REPORT_INTERVAL = 5.0

        /** `pa` in the headset's pings (PROTOCOL.md, `ping`). */
        const val LINING_UP = 1
        const val LOCKED = 2
        private val PAIRING_NAMES = listOf("waiting", "liningUp", "locked")
    }
}
