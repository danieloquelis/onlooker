package dev.onlooker.app.experiment

import android.Manifest
import android.app.Activity
import android.content.pm.PackageManager
import android.graphics.Color
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraManager
import android.opengl.GLES20
import android.opengl.GLSurfaceView
import android.os.Build
import android.os.Bundle
import android.os.PowerManager
import android.os.SystemClock
import android.view.Gravity
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.TextView
import com.google.ar.core.ArCoreApk
import com.google.ar.core.CameraConfig
import com.google.ar.core.CameraConfigFilter
import com.google.ar.core.Config
import com.google.ar.core.Session
import java.util.EnumSet
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10
import kotlin.math.sqrt

/**
 * The ARCore experiment (docs/ROADMAP.md, "Next"): how well ARCore tracks,
 * how exactly the camera stamps its frames, and what depth it gives, in
 * numbers against the marks in Marks.kt. It shows the camera and the
 * figures, and logs them (ExperimentLog).
 *
 * Start options, as intent extras: `fps` 30 or 60 (60), `depth` on or off
 * (on), `update` blocking or latest (blocking), `gyro` on or off (on;
 * off, no stretch counts as standing still).
 */
class ArCoreExperimentActivity : Activity(), GLSurfaceView.Renderer, SensorEventListener {
    private lateinit var view: GLSurfaceView
    private lateinit var text: TextView
    private lateinit var log: ExperimentLog
    private lateinit var measurements: Measurements
    private var session: Session? = null
    private var background: CameraBackground? = null
    private var installAsked = false
    private var width = 0
    private var height = 0
    private var failureLogged = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        log = ExperimentLog(this)
        val power = getSystemService(PowerManager::class.java)
        measurements = Measurements(log, { power.currentThermalStatus }) { figures -> runOnUiThread { text.text = figures } }

        view = GLSurfaceView(this).apply {
            setEGLContextClientVersion(2)
            setRenderer(this@ArCoreExperimentActivity)
            renderMode = GLSurfaceView.RENDERMODE_CONTINUOUSLY
        }
        text = TextView(this).apply {
            setTextColor(Color.WHITE)
            setBackgroundColor(Color.argb(160, 0, 0, 0))
            textSize = 13f
            setPadding(24, 24, 24, 24)
            setText("Starting ARCore")
        }
        setContentView(FrameLayout(this).apply {
            addView(view)
            addView(text, FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.BOTTOM))
        })
    }

    override fun onResume() {
        super.onResume()
        if (checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(arrayOf(Manifest.permission.CAMERA), 0)
            return
        }
        try {
            if (session == null) {
                if (ArCoreApk.getInstance().requestInstall(this, !installAsked) == ArCoreApk.InstallStatus.INSTALL_REQUESTED) {
                    installAsked = true
                    return
                }
                session = open()
            }
            session?.resume()
        } catch (e: Exception) {
            log.line("failed", "why" to e.toString())
            text.text = "ARCore did not start: $e"
            return
        }
        if (intent.getStringExtra("gyro") != "off") getSystemService(SensorManager::class.java).let { sensors ->
            sensors.registerListener(this, sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE), SensorManager.SENSOR_DELAY_GAME)
            sensors.registerListener(this, sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER), SensorManager.SENSOR_DELAY_GAME)
        }
        view.onResume()
    }

    override fun onPause() {
        super.onPause()
        getSystemService(SensorManager::class.java).unregisterListener(this)
        view.onPause()
        session?.pause()
    }

    override fun onDestroy() {
        view.queueEvent { measurements.finish() }
        session?.close()
        session = null
        super.onDestroy()
    }

    override fun onRequestPermissionsResult(code: Int, permissions: Array<String>, results: IntArray) {
        if (results.firstOrNull() != PackageManager.PERMISSION_GRANTED) text.text = "The experiment needs the camera."
    }

    /** Opens ARCore with the camera and the depth the start options ask for, and logs what the phone offers. */
    private fun open(): Session {
        val session = Session(this)
        val wantedFps = intent.getStringExtra("fps")?.toIntOrNull() ?: 60
        val wantDepth = intent.getStringExtra("depth") != "off"
        val latest = intent.getStringExtra("update") == "latest"

        val filter = CameraConfigFilter(session)
            .setTargetFps(EnumSet.allOf(CameraConfig.TargetFps::class.java))
            .setDepthSensorUsage(EnumSet.allOf(CameraConfig.DepthSensorUsage::class.java))
            .setStereoCameraUsage(EnumSet.allOf(CameraConfig.StereoCameraUsage::class.java))
        val offered = session.getSupportedCameraConfigs(filter)
        for (camera in offered) logCamera("offered", camera)
        val chosen = offered.firstOrNull { it.fpsRange.upper == wantedFps } ?: offered.first()
        session.cameraConfig = chosen
        logCamera("camera", chosen)

        val automatic = session.isDepthModeSupported(Config.DepthMode.AUTOMATIC)
        val raw = session.isDepthModeSupported(Config.DepthMode.RAW_DEPTH_ONLY)
        session.configure(Config(session).apply {
            updateMode = if (latest) Config.UpdateMode.LATEST_CAMERA_IMAGE else Config.UpdateMode.BLOCKING
            lightEstimationMode = Config.LightEstimationMode.DISABLED
            depthMode = if (wantDepth && automatic) Config.DepthMode.AUTOMATIC else Config.DepthMode.DISABLED
        })

        val characteristics = getSystemService(CameraManager::class.java).getCameraCharacteristics(chosen.cameraId)
        log.line("start", "model" to Build.MODEL, "android" to Build.VERSION.RELEASE,
            "wantedFps" to wantedFps, "depthAsked" to wantDepth, "update" to (if (latest) "latest" else "blocking"),
            "gyro" to (intent.getStringExtra("gyro") != "off"), "depthAutomatic" to automatic, "depthRaw" to raw,
            // 1: the camera's times are on the clock since boot, and comparable with it. 0: on a clock of its own.
            "timestampSource" to characteristics.get(CameraCharacteristics.SENSOR_INFO_TIMESTAMP_SOURCE),
            "lensFacing" to characteristics.get(CameraCharacteristics.LENS_FACING),
            "log" to log.file.name)
        return session
    }

    private fun logCamera(what: String, camera: CameraConfig) = log.line(what,
        "id" to camera.cameraId, "fpsLow" to camera.fpsRange.lower, "fpsHigh" to camera.fpsRange.upper,
        "image" to "${camera.imageSize.width}x${camera.imageSize.height}",
        "texture" to "${camera.textureSize.width}x${camera.textureSize.height}",
        "depthSensor" to camera.depthSensorUsage.name, "stereo" to camera.stereoCameraUsage.name)

    // The GL thread.

    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        background = CameraBackground()
    }

    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
        GLES20.glViewport(0, 0, width, height)
        this.width = width
        this.height = height
    }

    override fun onDrawFrame(gl: GL10?) {
        GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT)
        val session = session ?: return
        val background = background ?: return
        try {
            session.setCameraTextureName(background.texture)
            @Suppress("DEPRECATION")
            session.setDisplayGeometry(windowManager.defaultDisplay.rotation, width, height)
            val frame = session.update()
            val sinceBoot = SystemClock.elapsedRealtimeNanos()
            val monotonic = System.nanoTime()
            background.draw(frame)
            measurements.onFrame(frame, sinceBoot, monotonic)
        } catch (e: Exception) {
            if (!failureLogged) {
                failureLogged = true
                log.line("failed", "why" to e.toString())
            }
        }
    }

    // The gyroscope: says when the phone moves, so standing still is not
    // ARCore's own word. It and the accelerometer also go into the
    // `motion` lines, a second at a time.

    override fun onSensorChanged(event: SensorEvent) {
        val x = event.values[0]; val y = event.values[1]; val z = event.values[2]
        if (event.sensor.type == Sensor.TYPE_ACCELEROMETER) {
            measurements.pulled(x, y, z)
            return
        }
        val rate = sqrt(x * x + y * y + z * z)
        measurements.turned(x, y, z, event.timestamp)
        if (rate > MOVING) measurements.moved(event.timestamp)
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {}

    private companion object {
        /** A turn rate above this is the phone moving, rad/s. Chosen: a phone on a desk reads a tenth of it, a hand more. */
        const val MOVING = 0.03f
    }
}
