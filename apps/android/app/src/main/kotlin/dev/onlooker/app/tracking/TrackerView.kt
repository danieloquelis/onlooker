package dev.onlooker.app.tracking

import android.app.Activity
import android.opengl.GLES20
import android.opengl.GLSurfaceView
import com.google.ar.core.ArCoreApk
import com.google.ar.core.CameraConfig
import com.google.ar.core.CameraConfigFilter
import com.google.ar.core.Config
import com.google.ar.core.Session
import com.google.ar.core.TrackingState
import dev.onlooker.app.experiment.CameraBackground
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
)

/**
 * The phone's tracker: ARCore, with its camera image drawn behind
 * everything. It waits for each camera frame and hands it to `onFrame` on
 * the drawing thread.
 *
 * ARCore's camera pose is already the wire's: its axes are the image's,
 * right and up, with the lens looking along -z, and the image is the
 * sensor's, landscape.
 */
class TrackerView(private val activity: Activity, private val onFrame: (CameraFrame) -> Unit) :
    GLSurfaceView(activity), GLSurfaceView.Renderer {

    /** Why the tracker is not running, or null. Read from any thread. */
    @Volatile var problem: String? = null
        private set

    // The session is made and used on the drawing thread, but for resume
    // and pause, which the main thread calls while that thread is stopped.
    private var session: Session? = null
    private var background: CameraBackground? = null
    private var installAsked = false
    private var viewWidth = 1
    private var viewHeight = 1
    @Volatile private var cleanMapAsked = false
    private var map = 0

    init {
        setEGLContextClientVersion(2)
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
        } catch (e: Exception) {
            problem = "The tracker did not start: ${e.message ?: e.javaClass.simpleName}"
        }
        onResume()
    }

    fun stop() {
        onPause()
        session?.pause()
    }

    fun close() {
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
        background = CameraBackground()
    }

    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
        GLES20.glViewport(0, 0, width, height)
        viewWidth = width
        viewHeight = height
    }

    override fun onDrawFrame(gl: GL10?) {
        GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT)
        val background = background ?: return
        try {
            if (cleanMapAsked) {
                cleanMapAsked = false
                // ARCore has no call that forgets its map: a new session does.
                session?.close()
                session = open().also { it.resume() }
                map++
            }
            val session = session ?: return
            session.setCameraTextureName(background.texture)
            session.setDisplayGeometry(display.rotation, viewWidth, viewHeight)
            val frame = session.update()
            background.draw(frame)
            if (frame.timestamp == 0L) return
            val camera = frame.camera
            val pose = camera.pose
            val lens = camera.textureIntrinsics
            onFrame(
                CameraFrame(
                    time = PhoneClock.of(frame.timestamp),
                    position = pose.translation,
                    rotation = pose.rotationQuaternion,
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
                ),
            )
            problem = null
        } catch (e: Exception) {
            problem = "The tracker stopped: ${e.message ?: e.javaClass.simpleName}"
        }
    }
}
