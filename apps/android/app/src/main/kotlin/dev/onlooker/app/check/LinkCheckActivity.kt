package dev.onlooker.app.check

import android.os.Build
import android.os.Bundle
import android.os.SystemClock
import android.util.Log
import android.view.Gravity
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.TextView
import androidx.activity.ComponentActivity
import dev.onlooker.app.core.OnlookerCore
import dev.onlooker.app.core.PhoneLink
import dev.onlooker.app.core.VideoDecoder
import kotlin.math.roundToLong

/**
 * The link check: the phone's side of the link with made-up poses, for a
 * stand-in headset (core/tools/fake_headset.cpp) to send a recorded stream
 * to. It takes the video, decodes it and draws it. No camera, no tracking.
 * README.md, "The link check".
 *
 * Once a second it writes a line of counts to the log under the tag
 * OnlookerLinkCheck, and shows the same on the screen.
 */
class LinkCheckActivity : ComponentActivity() {
    private lateinit var picture: PictureView
    private lateinit var counts: TextView
    private var worker: Thread? = null
    @Volatile private var running = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        picture = PictureView(this)
        counts = TextView(this).apply {
            setTextColor(0xffffffff.toInt())
            setShadowLayer(4f, 0f, 0f, 0xff000000.toInt())
            textSize = 13f
            setPadding(32, 96, 32, 32)
            text = "Onlooker core ${OnlookerCore.version()}: waiting for a headset"
        }
        setContentView(FrameLayout(this).apply {
            addView(picture)
            addView(counts, FrameLayout.LayoutParams(-1, -2, Gravity.TOP))
        })
    }

    override fun onResume() {
        super.onResume()
        picture.onResume()
        running = true
        worker = Thread(::work, "onlooker-link-check").also { it.start() }
    }

    override fun onPause() {
        running = false
        worker?.join()
        worker = null
        picture.onPause()
        super.onPause()
    }

    /** The phone's clock, seconds: the one camera frames are stamped with. */
    private fun now(): Double = SystemClock.elapsedRealtimeNanos() / 1e9

    private fun work() {
        val link = try {
            PhoneLink.open(now())
        } catch (e: java.io.IOException) {
            say("cannot listen: ${e.message}")
            return
        }
        val decoder = VideoDecoder()
        link.setKey(OnlookerCore.standInKey())
        link.setDetails(PhoneLink.Details(Build.MODEL, QR_MM, LEVER_MM, INTR))

        var nextPose = now()
        var tick = now()
        var frames = 0L
        var keyFrames = 0L
        var shownAt = 0L
        var framesAt = 0L
        val ages = ArrayList<Double>()
        val decodeTimes = ArrayList<Double>()
        val copyTimes = ArrayList<Double>()
        while (running) {
            val now = now()
            while (true) {
                val e = link.nextEvent(now) ?: break
                when (e.kind) {
                    PhoneLink.Event.HELLO -> Log.i(TAG, "hello from a headset" + if (e.reset) ", a new pairing" else "")
                    PhoneLink.Event.VIDEO_OPENED -> Log.i(TAG, "video opened")
                    PhoneLink.Event.VIDEO_CLOSED -> Log.i(TAG, "video closed")
                    PhoneLink.Event.LOST -> Log.i(TAG, "the headset went quiet")
                    PhoneLink.Event.BYE -> Log.i(TAG, "the headset said bye")
                }
            }
            if (now >= nextPose) {
                // A camera keeps exact time: the pose carries the moment it
                // was due, to the five decimals the wire carries.
                if (nextPose < now - POSE_LATE) nextPose = now
                val pt = (nextPose * 1e5).roundToLong() / 1e5
                nextPose += POSE_INTERVAL
                link.sendPose(pt, POSITION, ROTATION, TRACKING, EPOCH, key = true)
            }
            // One picture each time round at most, so the poses keep their time.
            var busy = false
            while (!busy) {
                val started = now()
                val packet = link.decodeNextVideo(decoder) ?: break
                if (packet.kind == PhoneLink.Packet.SETTINGS) continue
                busy = true
                decodeTimes.add(now() - started)
                frames++
                if (packet.kind == PhoneLink.Packet.KEY_FRAME) keyFrames++
                while (true) {
                    val frame = decoder.nextFrame() ?: break
                    frame.use {
                        val copying = now()
                        picture.show(it)
                        copyTimes.add(now() - copying)
                        // From the moment the frame stands for to the moment
                        // it is ready to draw. The stand-in headset stamps a
                        // frame a little ahead, so this can be below zero.
                        ages.add(now() - it.timestamp)
                    }
                }
            }
            if (now - tick >= 1.0) {
                val s = link.state()
                val d = decoder.stats()
                val shown = picture.drawn.get()
                ages.sort()
                val line = "received ${s.videoPackets} (${frames - framesAt}/s), key frames $keyFrames, " +
                    "left out ${s.videoDropped}, decoded ${d.decoded}, failed ${d.failed}, " +
                    "dropped ${d.dropped}, sessions ${d.sessions}, drawn $shown (${shown - shownAt}/s), " +
                    "passed over ${picture.passedOver.get()}, poses ${s.posesSent}, pings ${s.pings}" +
                    if (ages.isEmpty()) "" else ", ready %.0f ms after its moment (median), decode %.1f ms, copy %.1f ms".format(
                        ages[ages.size / 2] * 1000, decodeTimes.sorted()[decodeTimes.size / 2] * 1000,
                        copyTimes.sorted()[copyTimes.size / 2] * 1000,
                    )
                Log.i(TAG, line)
                say(line.replace(", ", "\n"))
                ages.clear()
                decodeTimes.clear()
                copyTimes.clear()
                framesAt = frames
                shownAt = shown
                tick = now
            }
            if (!busy) Thread.sleep(1)
        }
        decoder.close()
        link.close()
    }

    private fun say(text: String) = runOnUiThread { counts.text = text }

    private companion object {
        const val TAG = "OnlookerLinkCheck"

        // Made up, as the stand-in phone's are (core/tools/fake_phone.cpp):
        // nothing here is measured, and nothing reads a code.
        const val QR_MM = 50f
        val LEVER_MM = floatArrayOf(47f, -21f, 8f)
        val INTR = floatArrayOf(1500f, 1500f, 960f, 720f, 1920f, 1440f)
        val POSITION = floatArrayOf(0f, 1f, -2f)
        val ROTATION = floatArrayOf(0f, -1f, 0f, 0f)
        const val TRACKING = 2
        const val EPOCH = 1
        /** A pose for each camera frame at 30 a second, every one a key image. */
        const val POSE_INTERVAL = 1.0 / 30
        /** Later than this, the pose times start again from now. */
        const val POSE_LATE = 0.1
    }
}
