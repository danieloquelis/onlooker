package dev.onlooker.app.experiment

import android.Manifest
import android.app.Activity
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.Color
import android.graphics.Matrix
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
import com.google.ar.core.Coordinates2d
import com.google.ar.core.Frame
import com.google.ar.core.Session
import com.google.ar.core.exceptions.NotYetAvailableException
import dev.onlooker.app.picture.PersonSegmenter
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.FloatBuffer
import java.util.EnumSet
import java.util.Locale
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

/**
 * The people-mask experiment: can the phone find the person in its own
 * camera image fast enough and well enough to put them in front of the
 * headset's content? In numbers against the marks in MaskMarks.kt.
 *
 * The camera is ARCore's, set up as the app sets it up. Each camera image
 * goes to the mask model when the one before is done; an image that comes
 * while a mask is being made gets none. The masks are the app's own
 * (picture/PersonSegmenter.kt), on the graphics chip or the processor. The
 * screen shows the camera with the mask over it, and a still of the screen
 * is saved every three seconds: by turns the person tinted, and everything
 * but the person covered, as content behind them would be.
 *
 * Start options, as intent extras: `delegate` gpu or cpu (gpu), `stills`
 * on or off (on).
 */
class MaskExperimentActivity : Activity(), GLSurfaceView.Renderer {
    private lateinit var view: GLSurfaceView
    private lateinit var text: TextView
    private lateinit var log: ExperimentLog
    private var session: Session? = null
    private var background: CameraBackground? = null
    private var overlay: MaskOverlay? = null
    private var installAsked = false
    private var width = 0
    private var height = 0
    private var failureLogged = false
    private var gpu = true
    // The worker's own.
    private var segmenter: PersonSegmenter? = null
    private var maskInfoLogged = false
    private var stills = true

    // The worker is given the display's priority: at the default, Android moves it to the slow cores after a few seconds.
    private val worker = Executors.newSingleThreadExecutor { work ->
        Thread({ android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_DISPLAY); work.run() }, "mask")
    }
    private val files = Executors.newSingleThreadExecutor()
    private val busy = AtomicBoolean(false)

    /** A mask the worker has made, waiting for the GL thread. */
    @Volatile private var made: PersonSegmenter.Mask? = null

    // Counted between two `counts` lines. The mask figures are written by the worker.
    private val lock = Any()
    private val maskMs = Series()
    private val maskAgeMs = Series()
    // One mask's time in its parts: making the model's picture, the model, reading the mask out.
    private val pictureMs = Series()
    private val modelMs = Series()
    private val readMs = Series()
    private var masks = 0
    private var frames = 0
    private var countedFrom = 0L
    private var startedAt = 0L
    private var lastFrameTime = 0L
    private var lastStill = 0L
    private var stillCount = 0
    private var imageSize = ""
    private var maskSize = ""

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        log = ExperimentLog(this, "mask")
        gpu = intent.getStringExtra("delegate") != "cpu"
        stills = intent.getStringExtra("stills") != "off"
        view = GLSurfaceView(this).apply {
            setEGLContextClientVersion(2)
            setRenderer(this@MaskExperimentActivity)
            renderMode = GLSurfaceView.RENDERMODE_CONTINUOUSLY
        }
        text = TextView(this).apply {
            setTextColor(Color.WHITE)
            setBackgroundColor(Color.argb(160, 0, 0, 0))
            textSize = 13f
            setPadding(24, 24, 24, 24)
            setText("Starting")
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
            text.text = "Did not start: $e"
            return
        }
        view.onResume()
    }

    override fun onPause() {
        super.onPause()
        view.onPause()
        session?.pause()
    }

    override fun onDestroy() {
        worker.execute {
            segmenter?.close()
            segmenter = null
        }
        worker.shutdown()
        files.shutdown()
        session?.close()
        session = null
        log.close()
        super.onDestroy()
    }

    override fun onRequestPermissionsResult(code: Int, permissions: Array<String>, results: IntArray) {
        if (results.firstOrNull() != PackageManager.PERMISSION_GRANTED) text.text = "The experiment needs the camera."
    }

    /** ARCore as the app opens it (tracking/TrackerView.kt). */
    private fun open(): Session {
        val session = Session(this)
        val filter = CameraConfigFilter(session).setTargetFps(EnumSet.allOf(CameraConfig.TargetFps::class.java))
        val chosen = session.getSupportedCameraConfigs(filter).maxBy { it.fpsRange.upper }
        session.cameraConfig = chosen
        session.configure(Config(session).apply {
            updateMode = Config.UpdateMode.BLOCKING
            lightEstimationMode = Config.LightEstimationMode.DISABLED
            depthMode = Config.DepthMode.DISABLED
            planeFindingMode = Config.PlaneFindingMode.DISABLED
        })
        imageSize = "${chosen.imageSize.width}x${chosen.imageSize.height}"
        log.line("start", "model" to Build.MODEL, "android" to Build.VERSION.RELEASE,
            "fpsHigh" to chosen.fpsRange.upper, "image" to imageSize,
            "texture" to "${chosen.textureSize.width}x${chosen.textureSize.height}",
            "delegate" to (if (gpu) "gpu" else "cpu"), "stills" to stills, "log" to log.file.name)
        return session
    }

    // The GL thread.

    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        background = CameraBackground()
        overlay = MaskOverlay()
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
        val overlay = overlay ?: return
        try {
            session.setCameraTextureName(background.texture)
            @Suppress("DEPRECATION")
            session.setDisplayGeometry(windowManager.defaultDisplay.rotation, width, height)
            val frame = session.update()
            val now = SystemClock.elapsedRealtimeNanos()
            background.draw(frame)
            if (frame.timestamp == 0L || frame.timestamp == lastFrameTime) return
            lastFrameTime = frame.timestamp
            if (startedAt == 0L) { startedAt = now; countedFrom = now; lastStill = now }
            frames++
            hand(frame)
            made?.let { overlay.take(it.bytes, it.width, it.height); made = null }
            // By turns: the person tinted, and everything but the person covered.
            val cover = stillCount % 2 == 1
            overlay.draw(frame, cover)
            if (stills && now - lastStill >= STILL_EVERY_NS && overlay.has) {
                lastStill = now
                save(if (cover) "cover" else "tint")
                stillCount++
            }
            if (now - countedFrom >= COUNTS_EVERY_NS) counts(now)
        } catch (e: Exception) {
            if (!failureLogged) {
                failureLogged = true
                log.line("failed", "why" to e.toString())
            }
        }
    }

    /** Gives this frame's camera image to the worker, unless it is still on the one before. */
    private fun hand(frame: Frame) {
        if (!busy.compareAndSet(false, true)) return
        val image = try { frame.acquireCameraImage() } catch (e: NotYetAvailableException) { busy.set(false); return }
        val taken = frame.timestamp
        worker.execute {
            try {
                val began = SystemClock.elapsedRealtimeNanos()
                val segmenter = segmenter ?: PersonSegmenter(this, gpu).also { segmenter = it }
                val result = segmenter.mask(image, taken / 1_000_000)
                val done = SystemClock.elapsedRealtimeNanos()
                made = result
                if (!maskInfoLogged) {
                    maskInfoLogged = true
                    log.line("masks", "count" to segmenter.masksGiven, "width" to result.width, "height" to result.height)
                }
                synchronized(lock) {
                    masks++
                    pictureMs.add(segmenter.pictureMs)
                    modelMs.add(segmenter.modelMs)
                    readMs.add(segmenter.readMs)
                    maskMs.add((done - began) / 1e6)
                    // The camera's times are on the clock since boot on this phone (the ARCore experiment's `timestampSource`).
                    maskAgeMs.add((done - taken) / 1e6)
                    maskSize = "${result.width}x${result.height}"
                }
            } catch (e: Exception) {
                if (!failureLogged) {
                    failureLogged = true
                    log.line("failed", "why" to e.toString())
                }
            } finally {
                image.close()
                busy.set(false)
            }
        }
    }

    private fun counts(now: Long) {
        val seconds = (now - countedFrom) / 1e9
        val thermal = getSystemService(PowerManager::class.java).currentThermalStatus
        val framesASecond = frames / seconds
        val line: String
        synchronized(lock) {
            val masksASecond = masks / seconds
            log.line("counts", "since" to (now - startedAt) / 1e9, "framesASecond" to framesASecond,
                "masksASecond" to masksASecond, "maskMs50" to maskMs.at(0.5), "maskMs95" to maskMs.at(0.95),
                "maskMsMax" to maskMs.max(), "ageMs50" to maskAgeMs.at(0.5), "ageMs95" to maskAgeMs.at(0.95),
                "pictureMs50" to pictureMs.at(0.5), "modelMs50" to modelMs.at(0.5), "readMs50" to readMs.at(0.5),
                "image" to imageSize, "mask" to maskSize, "thermal" to thermal, "stills" to stillCount)
            line = String.format(Locale.ROOT,
                "camera %.1f a second (mark %.0f)\nmasks %.1f a second (mark %.0f)\n" +
                    "one mask %.0f ms, 95 in 100 under %.0f (mark %.0f)\nmask age 95 in 100 under %.0f ms (mark %.0f)\n" +
                    "image %s, mask %s\nthermal %d (mark %d after 3 min), %.0f s, %d stills",
                framesASecond, MaskMarks.FRAMES_A_SECOND_MIN, masksASecond, MaskMarks.MASKS_A_SECOND_MIN,
                maskMs.at(0.5), maskMs.at(0.95), MaskMarks.MASK_MS_MAX, maskAgeMs.at(0.95), MaskMarks.MASK_AGE_MS_MAX,
                imageSize, maskSize, thermal, MaskMarks.THERMAL_MAX, (now - startedAt) / 1e9, stillCount)
            masks = 0; maskMs.clear(); maskAgeMs.clear(); pictureMs.clear(); modelMs.clear(); readMs.clear()
        }
        frames = 0
        countedFrom = now
        runOnUiThread { text.text = line }
    }

    /** Saves what was just drawn, at half size, beside the log. */
    private fun save(kind: String) {
        val pixels = ByteBuffer.allocateDirect(width * height * 4).order(ByteOrder.nativeOrder())
        GLES20.glReadPixels(0, 0, width, height, GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, pixels)
        val w = width; val h = height
        val file = File(log.file.parentFile, log.file.nameWithoutExtension + String.format(Locale.ROOT, "-%03d-%s.jpg", stillCount, kind))
        files.execute {
            try {
                val whole = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888).apply { copyPixelsFromBuffer(pixels) }
                // GL's rows run upwards: turn the picture over, and halve it.
                val small = Bitmap.createBitmap(whole, 0, 0, w, h, Matrix().apply { setScale(0.5f, -0.5f) }, true)
                file.outputStream().use { small.compress(Bitmap.CompressFormat.JPEG, 90, it) }
                whole.recycle(); small.recycle()
            } catch (e: Exception) {
                log.line("failed", "why" to "still: $e")
            }
        }
    }

    private companion object {
        const val COUNTS_EVERY_NS = 5_000_000_000L
        const val STILL_EVERY_NS = 3_000_000_000L
    }
}

/** Draws the mask over the camera. Made and used on the GL thread. */
private class MaskOverlay {
    private val texture: Int
    private val program: Int
    private val corners = floats(floatArrayOf(-1f, -1f, 1f, -1f, -1f, 1f, 1f, 1f))
    private val imageCorners = floats(FloatArray(8))
    var has = false
        private set

    init {
        val names = IntArray(1)
        GLES20.glGenTextures(1, names, 0)
        texture = names[0]
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR)
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR)
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE)
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE)
        program = GLES20.glCreateProgram()
        GLES20.glAttachShader(program, shader(GLES20.GL_VERTEX_SHADER,
            "attribute vec2 corner; attribute vec2 where; varying vec2 at;" +
                "void main() { gl_Position = vec4(corner, 0.0, 1.0); at = where; }"))
        // `at` is a place in the camera image as it comes, on its side. The mask
        // was made from that image after a quarter turn clockwise: its x runs
        // against the image's y, its y along the image's x.
        GLES20.glAttachShader(program, shader(GLES20.GL_FRAGMENT_SHADER,
            "precision mediump float; uniform sampler2D mask; uniform float cover; varying vec2 at;" +
                "void main() { float person = smoothstep(0.4, 0.6, texture2D(mask, vec2(1.0 - at.y, at.x)).r);" +
                "gl_FragColor = mix(vec4(1.0, 0.0, 1.0, 0.5 * person), vec4(0.1, 0.3, 1.0, 1.0 - person), cover); }"))
        GLES20.glLinkProgram(program)
    }

    fun take(bytes: ByteBuffer, width: Int, height: Int) {
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
        GLES20.glPixelStorei(GLES20.GL_UNPACK_ALIGNMENT, 1)
        GLES20.glTexImage2D(GLES20.GL_TEXTURE_2D, 0, GLES20.GL_LUMINANCE, width, height, 0,
            GLES20.GL_LUMINANCE, GLES20.GL_UNSIGNED_BYTE, bytes)
        has = true
    }

    fun draw(frame: Frame, cover: Boolean) {
        if (!has) return
        frame.transformCoordinates2d(Coordinates2d.OPENGL_NORMALIZED_DEVICE_COORDINATES, corners,
            Coordinates2d.IMAGE_NORMALIZED, imageCorners)
        GLES20.glEnable(GLES20.GL_BLEND)
        GLES20.glBlendFunc(GLES20.GL_SRC_ALPHA, GLES20.GL_ONE_MINUS_SRC_ALPHA)
        GLES20.glUseProgram(program)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
        GLES20.glUniform1i(GLES20.glGetUniformLocation(program, "mask"), 0)
        GLES20.glUniform1f(GLES20.glGetUniformLocation(program, "cover"), if (cover) 1f else 0f)
        val corner = GLES20.glGetAttribLocation(program, "corner")
        val where = GLES20.glGetAttribLocation(program, "where")
        corners.position(0); imageCorners.position(0)
        GLES20.glVertexAttribPointer(corner, 2, GLES20.GL_FLOAT, false, 0, corners)
        GLES20.glVertexAttribPointer(where, 2, GLES20.GL_FLOAT, false, 0, imageCorners)
        GLES20.glEnableVertexAttribArray(corner); GLES20.glEnableVertexAttribArray(where)
        GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, 4)
        GLES20.glDisableVertexAttribArray(corner); GLES20.glDisableVertexAttribArray(where)
        GLES20.glDisable(GLES20.GL_BLEND)
    }

    private fun shader(type: Int, source: String): Int = GLES20.glCreateShader(type).also {
        GLES20.glShaderSource(it, source); GLES20.glCompileShader(it)
    }

    private fun floats(values: FloatArray): FloatBuffer =
        ByteBuffer.allocateDirect(values.size * 4).order(ByteOrder.nativeOrder()).asFloatBuffer().apply { put(values); position(0) }
}
