package dev.onlooker.app.tracking

import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.app.Activity
import android.opengl.EGL14
import android.opengl.EGLExt
import android.opengl.GLES20
import javax.microedition.khronos.egl.EGL10
import android.opengl.GLSurfaceView
import com.google.ar.core.ArCoreApk
import com.google.ar.core.CameraConfig
import com.google.ar.core.CameraConfigFilter
import com.google.ar.core.Config
import com.google.ar.core.Coordinates2d
import com.google.ar.core.Frame
import com.google.ar.core.Session
import com.google.ar.core.TrackingState
import dev.onlooker.app.picture.Compositor
import dev.onlooker.app.picture.PeopleInFront
import dev.onlooker.app.picture.PeopleMask
import dev.onlooker.app.picture.Picture
import dev.onlooker.app.picture.PictureFeed
import dev.onlooker.app.recording.PictureSink
import java.util.EnumSet
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

/**
 * One camera frame as the tracker gives it, in the wire's convention
 * (PROTOCOL.md, "Coordinates"): the back lens in the tracker's own space,
 * right-handed, y up, metres; the camera's frame is the sensor's.
 */
class CameraFrame(
    /** The frame's time on the phone's clock, seconds. */
    val time: Double,
    val position: FloatArray,
    /** x, y, z, w. */
    val rotation: FloatArray,
    /** 2 normal, 1 limited, 0 none. */
    val state: Int,
    /** fx, fy, cx, cy, width, height of the camera image, pixels. */
    val intr: FloatArray,
    /** Goes up by one each time the tracker starts again with a clean map. */
    val map: Int,
    /** The phone has just moved after standing still (StillHold): the step to this pose is the phone's own, however long. */
    val released: Boolean = false,
)

/**
 * The phone's tracker and its picture: ARCore, with the camera's image
 * drawn behind everything, and the headset's pictures over it while they
 * come. It waits for each camera frame and hands it to `onFrame` on the
 * drawing thread, which says whether the frame is a key frame: its image
 * is then kept for the picture drawn for it. `pictures` gives the feed of
 * the headset's pictures, or null while there is none.
 *
 * ARCore's camera pose is already the wire's: its axes are the image's,
 * right and up, with the lens looking along -z, and the image is the
 * sensor's, landscape.
 *
 * While the phone stands still its pose is held (StillHold), unless
 * `holdOn` is false.
 */
class TrackerView(
    private val activity: Activity,
    private val pictures: () -> PictureFeed?,
    private val onFrame: (CameraFrame) -> Boolean,
) : GLSurfaceView(activity), GLSurfaceView.Renderer, SensorEventListener {

    /** What a debug build may show of the pictures. Written on the drawing thread. */
    class Counts {
        @Volatile var keyImages = 0L
        @Volatile var composed = 0L
        /** Pictures whose camera image was no longer kept, or never was. */
        @Volatile var unmatched = 0L
        /** Pictures replaced by a newer one in the same frame. */
        @Volatile var skipped = 0L
        /** Pictures moved because the phone had turned. */
        @Volatile var turned = 0L
        /** From a picture's moment to the frame it was drawn in, seconds: the last, and the most. */
        @Volatile var age = 0.0
        @Volatile var oldest = 0.0
        /** The camera texture's place for the camera image's top left corner. */
        @Volatile var topLeft: FloatArray? = null
        /** While people are shown in front of content (PeopleInFront): masks made, and key images that got none. */
        @Volatile var masks = 0L
        @Volatile var unmasked = 0L
        /** Pictures composed with a mask, and without one. */
        @Volatile var withPeople = 0L
        @Volatile var withoutPeople = 0L
        /** Standing still (StillHold): whether the pose is held, how many holds have ended, and how far the tracker has wandered from the held pose, metres. */
        @Volatile var holding = false
        @Volatile var releases = 0
        @Volatile var wander = 0f
        /** The farthest the tracker wandered from a held pose, metres. */
        @Volatile var wanderMost = 0f
    }

    val counts = Counts()

    /** Whether the pose is held while the phone stands still. Set before `start`. */
    @Volatile var holdOn = true
    private val stillRule = StillRule()
    private val hold = StillHold(stillRule)

    /** Takes each finished picture, on the drawing thread; null: nobody. Set from any thread. */
    @Volatile var sink: PictureSink? = null

    /** From a shown picture's camera image to the frame it was drawn in, seconds, and when it was shown. */
    @Volatile var delay = 0.0
    @Volatile var shownAt = Double.NEGATIVE_INFINITY

    /** Told of each headset picture shown, on the drawing thread: when, and its delay. */
    @Volatile var onShown: ((Double, Double) -> Unit)? = null

    /** Why the tracker is not running, or null. Read from any thread. */
    @Volatile var problem: String? = null
        private set

    // The session is made and used on the drawing thread, but for resume
    // and pause, which the main thread calls while that thread is stopped.
    private var session: Session? = null
    private var compositor: Compositor? = null
    // The people masks, made once PeopleInFront is on.
    private var people: PeopleMask? = null
    private var pictureAt = Double.NEGATIVE_INFINITY
    private var pictureWidth = DEFAULT_PICTURE_WIDTH
    private var installAsked = false
    private var viewWidth = 1
    private var viewHeight = 1
    @Volatile private var cleanMapAsked = false
    private var map = 0

    init {
        setEGLContextClientVersion(2)
        // A configuration a video encoder's surface can share, so that a
        // recording is drawn by this thread's own context.
        setEGLConfigChooser { egl, display ->
            val wanted = intArrayOf(
                EGL10.EGL_RED_SIZE, 8, EGL10.EGL_GREEN_SIZE, 8, EGL10.EGL_BLUE_SIZE, 8, EGL10.EGL_ALPHA_SIZE, 8,
                EGL10.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT,
                EGLExt.EGL_RECORDABLE_ANDROID, 1,
                EGL10.EGL_NONE,
            )
            val found = arrayOfNulls<EGLConfig>(1)
            val count = IntArray(1)
            check(egl.eglChooseConfig(display, wanted, found, 1, count) && count[0] > 0) { "no drawing configuration" }
            found[0]!!
        }
        setRenderer(this)
        renderMode = RENDERMODE_CONTINUOUSLY
    }

    /** Starts the camera and the tracker. The camera permission must be granted. */
    fun start() {
        try {
            if (session == null) {
                val status = ArCoreApk.getInstance().requestInstall(activity, !installAsked)
                if (status == ArCoreApk.InstallStatus.INSTALL_REQUESTED) {
                    installAsked = true
                    return
                }
                session = open()
            }
            session?.resume()
            problem = null
            if (holdOn) activity.getSystemService(SensorManager::class.java).let { sensors ->
                sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE)?.let {
                    sensors.registerListener(this, it, SensorManager.SENSOR_DELAY_GAME)
                }
            }
        } catch (e: Exception) {
            problem = "The tracker did not start: ${e.message ?: e.javaClass.simpleName}"
        }
        onResume()
    }

    fun stop() {
        onPause()
        activity.getSystemService(SensorManager::class.java).unregisterListener(this)
        // Not watched while stopped: the phone may have moved.
        stillRule.forget()
        session?.pause()
    }

    override fun onSensorChanged(event: SensorEvent) =
        stillRule.turned(event.values[0], event.values[1], event.values[2], event.timestamp)

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {}

    fun close() {
        people?.close()
        people = null
        session?.close()
        session = null
    }

    /** Starts the tracker again with a clean map, at the next frame. */
    fun cleanMap() {
        cleanMapAsked = true
    }

    private fun open(): Session {
        val session = Session(activity)
        // The camera with the most frames a second that the phone offers.
        val filter = CameraConfigFilter(session).setTargetFps(EnumSet.allOf(CameraConfig.TargetFps::class.java))
        session.cameraConfig = session.getSupportedCameraConfigs(filter).maxBy { it.fpsRange.upper }
        session.configure(Config(session).apply {
            // Every camera frame, each once.
            updateMode = Config.UpdateMode.BLOCKING
            lightEstimationMode = Config.LightEstimationMode.DISABLED
            depthMode = Config.DepthMode.DISABLED
            planeFindingMode = Config.PlaneFindingMode.DISABLED
        })
        return session
    }

    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        sink?.contextLost()
        compositor = Compositor()
    }

    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
        GLES20.glViewport(0, 0, width, height)
        viewWidth = width
        viewHeight = height
    }

    override fun onDrawFrame(gl: GL10?) {
        GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT)
        val compositor = compositor ?: return
        try {
            if (cleanMapAsked) {
                cleanMapAsked = false
                // ARCore has no call that forgets its map: a new session does.
                session?.close()
                session = open().also { it.resume() }
                map++
                compositor.forget()
                hold.forget()
            }
            val session = session ?: return
            session.setCameraTextureName(compositor.cameraTexture)
            session.setDisplayGeometry(display.rotation, viewWidth, viewHeight)
            val frame = session.update()
            compositor.frame(frame)
            if (frame.timestamp == 0L) return
            val camera = frame.camera
            val pose = camera.pose
            val lens = camera.textureIntrinsics
            // Only a frame that tracks has a pose to hold.
            val releases = hold.releases
            val (position, rotation) =
                if (holdOn && camera.trackingState == TrackingState.TRACKING)
                    hold.pose(frame.timestamp, pose.translation, pose.rotationQuaternion)
                else pose.translation to pose.rotationQuaternion
            counts.holding = hold.holding
            counts.releases = hold.releases
            counts.wander = hold.wander
            if (hold.wander > counts.wanderMost) counts.wanderMost = hold.wander
            val f = CameraFrame(
                time = PhoneClock.of(frame.timestamp),
                position = position,
                rotation = rotation,
                state = when (camera.trackingState) {
                    TrackingState.TRACKING -> 2
                    TrackingState.PAUSED -> 1
                    else -> 0
                },
                intr = floatArrayOf(
                    lens.focalLength[0], lens.focalLength[1], lens.principalPoint[0], lens.principalPoint[1],
                    lens.imageDimensions[0].toFloat(), lens.imageDimensions[1].toFloat(),
                ),
                map = map,
                released = hold.releases != releases,
            )
            // The pose goes out first: it never waits for an image.
            val key = onFrame(f)
            compositor.remember(f.time, f.rotation)
            if (key) {
                compositor.keep(f.time, f.rotation, f.intr, pictureWidth)
                counts.keyImages++
            }
            people(compositor, frame, f, key)
            val composed = compose(compositor, f)
            // No headset picture: the camera's own key image is the picture.
            if (!composed && key && PhoneClock.now() - pictureAt > PICTURE_TIMEOUT) {
                compositor.newestImage()?.let {
                    compositor.plain(it)
                    hand(compositor, it.time)
                }
            }
            // The headset's pictures while they come, the plain camera otherwise.
            if (PhoneClock.now() - pictureAt <= PICTURE_TIMEOUT) compositor.showResult(viewWidth, viewHeight)
            else compositor.showCamera(viewWidth, viewHeight)
            if (counts.topLeft == null) {
                val corner = FloatArray(2)
                frame.transformCoordinates2d(
                    Coordinates2d.IMAGE_PIXELS, floatArrayOf(0f, 0f), Coordinates2d.TEXTURE_NORMALIZED, corner,
                )
                counts.topLeft = corner
            }
            problem = null
        } catch (e: Exception) {
            problem = "The tracker stopped: ${e.message ?: e.javaClass.simpleName}"
        }
    }

    /**
     * People in front of content (PeopleInFront): asks for the mask of each
     * key image, and gives the compositor the masks that are ready. A mask
     * is ready a frame or two after its image, before the headset's picture
     * for that image has come.
     */
    private fun people(compositor: Compositor, frame: Frame, f: CameraFrame, key: Boolean) {
        compositor.peopleOn = PeopleInFront.on
        compositor.peopleMetres = PeopleInFront.metres
        if (!PeopleInFront.on) return
        val people = people ?: PeopleMask(activity).also { people = it }
        if (key) people.ask(frame, f.time)
        while (true) {
            val made = people.take() ?: break
            compositor.mask(made.time, made.mask)
        }
        counts.masks = people.made.get()
        counts.unmasked = people.missed.get()
        counts.withPeople = compositor.withPeople
        counts.withoutPeople = compositor.withoutPeople
    }

    /**
     * Draws the newest of the waiting pictures whose camera image is kept.
     * A picture whose image has not come yet waits on.
     */
    private fun hand(compositor: Compositor, time: Double) {
        sink?.picture(
            compositor.resultTexture, compositor.resultWidth, compositor.resultHeight,
            compositor.upright, compositor.turned, time,
        )
        // An encoder's surface may have been current: back to the screen's sizes.
        GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
        GLES20.glViewport(0, 0, viewWidth, viewHeight)
    }

    private fun compose(compositor: Compositor, f: CameraFrame): Boolean {
        val feed = pictures() ?: return false
        var chosen: Picture? = null
        var image: Compositor.Match.Found? = null
        val waiting = ArrayList<Picture>()
        for (picture in feed.take()) {
            when (val match = compositor.match(picture.time)) {
                is Compositor.Match.Found -> {
                    chosen?.let {
                        feed.done(it)
                        counts.skipped++
                    }
                    chosen = picture
                    image = match
                }
                Compositor.Match.Wait -> waiting.add(picture)
                Compositor.Match.None -> {
                    feed.done(picture)
                    counts.unmatched++
                }
            }
        }
        if (waiting.isNotEmpty()) feed.hold(waiting)
        val picture = chosen ?: return false
        val found = image ?: return false
        // The picture is the frame's upper half, and says how wide the
        // key images are to be kept.
        pictureWidth = picture.width
        compositor.compose(picture, found, f.intr)
        pictureAt = PhoneClock.now()
        val age = pictureAt - picture.time
        counts.age = age
        if (age > counts.oldest) counts.oldest = age
        counts.composed++
        if (compositor.lastTurn > 0) counts.turned++
        delay = pictureAt - found.time
        shownAt = pictureAt
        onShown?.invoke(pictureAt, delay)
        feed.done(picture)
        hand(compositor, found.time)
        return true
    }

    private companion object {
        /** The picture's width until the headset's first one says it: the package's. */
        const val DEFAULT_PICTURE_WIDTH = 1440

        /**
         * The headset's pictures count as coming if one was drawn this
         * recently, seconds. After a longer pause the plain camera is shown
         * again. The iPhone app's number.
         */
        const val PICTURE_TIMEOUT = 0.5
    }
}
