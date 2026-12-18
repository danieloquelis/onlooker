package dev.onlooker.app

import android.content.pm.ApplicationInfo
import android.Manifest
import android.content.pm.PackageManager
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.os.Build
import android.os.Bundle
import android.util.Log
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.background
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.Text
import androidx.compose.ui.Alignment
import androidx.compose.ui.unit.dp
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.viewinterop.AndroidView
import dev.onlooker.app.core.OnlookerCore
import dev.onlooker.app.pairing.LocalAddress
import dev.onlooker.app.pairing.PairingScreen
import dev.onlooker.app.pairing.PairingSession
import dev.onlooker.app.pairing.PhoneProfile
import dev.onlooker.app.tracking.CameraFrame
import dev.onlooker.app.tracking.TrackerView
import kotlinx.coroutines.delay
import kotlin.math.acos
import kotlin.math.sqrt

/**
 * The app's one screen so far: the camera's image with the headset's
 * pictures over it, and the pairing code in front until the headset is
 * lined up. The tracker sends a pose for each camera frame.
 */
class MainActivity : ComponentActivity(), SensorEventListener {
    private var session by mutableStateOf<PairingSession?>(null)
    private var address by mutableStateOf<String?>(null)
    private var problem by mutableStateOf<String?>(null)
    private var headsetHeard by mutableStateOf(false)
    // The code is in front until the headset has an alignment for the
    // tracker's map, and again when the person filming asks for it. Then
    // it goes when the headset's count of locks has gone up
    // (PROTOCOL.md, `ping`): a code left in view makes the headset pair
    // again and again.
    private var codeShown by mutableStateOf(true)
    private var locks = 0
    private var locksWhenAsked: Int? = null
    // The tracker's jumps counted when the code last went away. More since
    // then, or its small corrections adding up: the alignment no longer
    // fits, and the person filming is told.
    private var jumpsWhenLined = 0
    private var jumped by mutableStateOf(false)
    private var localAddress: LocalAddress? = null
    private lateinit var tracker: TrackerView
    private var debuggable = false
    private var cameraAsked = false

    // Granted: onResume follows and starts the tracker.
    private val askForCamera = registerForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        if (!granted) problem = "Onlooker needs the camera to track the phone"
    }

    // For the debug build's check of the tracker's axes. Written by the
    // sensor's thread and the tracker's.
    @Volatile private var gravity: FloatArray? = null
    @Volatile private var upInCamera: FloatArray? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // The code sits at the centre of the display, so the window must
        // cover all of it: under the bars and around the camera's hole.
        enableEdgeToEdge()
        window.attributes.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        val footer = "Onlooker core ${OnlookerCore.version()}, protocol ${OnlookerCore.protocolVersion()}"
        debuggable = applicationInfo.flags and ApplicationInfo.FLAG_DEBUGGABLE != 0
        tracker = TrackerView(this, { session?.pictures }, ::frame)
        setContent {
            val current = session
            val host = address
            val text = if (current != null && host != null)
                OnlookerCore.pairUrl(host, OnlookerCore.controlPort(), current.key, PairingSession.QR_MM)
            else null
            LaunchedEffect(current) {
                var ticks = 0
                while (current != null) {
                    if (current.cleanMapAsked()) tracker.cleanMap()
                    headsetHeard = current.headsetHeard()
                    val pairing = current.pairing()
                    locks = pairing.locks
                    val asked = locksWhenAsked
                    if (!pairing.lined) {
                        codeShown = true
                        locksWhenAsked = null
                    } else if (codeShown && (asked == null || pairing.locks > asked)) {
                        codeShown = false
                        jumpsWhenLined = current.jumps
                        current.clearShift()
                    }
                    jumped = !codeShown &&
                        (current.jumps > jumpsWhenLined || current.shift > PairingSession.SHIFT_TOLD_METRES)
                    problem = tracker.problem
                    if (debuggable && ++ticks % (1000 / STATE_INTERVAL_MS).toInt() == 0) logCounts(current)
                    delay(STATE_INTERVAL_MS)
                }
            }
            // For the check of what the code holds (README.md, "The pairing
            // screen"). The text has the key in it: debug builds only.
            LaunchedEffect(text) { if (debuggable && text != null) Log.d(TAG, "code $text") }
            val profile = current?.profile
            MaterialTheme(colorScheme = darkColorScheme()) {
                Box(Modifier.fillMaxSize()) {
                    AndroidView({ tracker }, Modifier.fillMaxSize())
                    if (codeShown) {
                        PairingScreen(
                            // No code for a model that is not known: its size could not be trusted.
                            text = if (profile != null) text else null,
                            displayWidthMm = profile?.displayWidthMm ?: 1.0,
                            status = problem ?: when {
                                profile == null -> "This phone model (${Build.MODEL}) is not known yet, so it cannot pair"
                                host == null -> "Join the Wi-Fi network the headset is on"
                                headsetHeard -> "The headset has read the code"
                                else -> "Look at this code through the headset"
                            },
                            footer = footer,
                        )
                    } else {
                        if (jumped) Text(
                            "The phone's tracking has shifted. Pair again so things line up.",
                            Modifier.align(Alignment.TopCenter).statusBarsPadding()
                                .padding(top = 48.dp, start = 24.dp, end = 24.dp)
                                .background(Color.Black.copy(alpha = 0.6f), RoundedCornerShape(12.dp))
                                .padding(horizontal = 16.dp, vertical = 10.dp),
                            color = Color.White, style = MaterialTheme.typography.titleMedium, textAlign = TextAlign.Center,
                        )
                        FilledTonalButton(
                            onClick = {
                                locksWhenAsked = locks
                                codeShown = true
                            },
                            Modifier.align(Alignment.BottomCenter).navigationBarsPadding().padding(24.dp),
                        ) { Text("Pair again") }
                    }
                }
            }
        }
    }

    // The link has the protocol's ports, and the tracker the camera, while
    // the screen is in front. Both are given up when it is not.
    override fun onStart() {
        super.onStart()
        localAddress = LocalAddress(this) { runOnUiThread { address = it } }
        try {
            session = PairingSession(PhoneProfile.of(Build.MODEL))
            problem = null
        } catch (e: java.io.IOException) {
            problem = "The link did not open: ${e.message}"
        }
    }

    override fun onResume() {
        super.onResume()
        if (checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) {
            if (!cameraAsked) {
                cameraAsked = true
                askForCamera.launch(Manifest.permission.CAMERA)
            }
            return
        }
        tracker.start()
        if (debuggable) getSystemService(SensorManager::class.java).let {
            it.registerListener(this, it.getDefaultSensor(Sensor.TYPE_GRAVITY), SensorManager.SENSOR_DELAY_UI)
        }
    }

    override fun onPause() {
        getSystemService(SensorManager::class.java).unregisterListener(this)
        tracker.stop()
        super.onPause()
    }

    override fun onStop() {
        localAddress?.close()
        localAddress = null
        session?.close()
        session = null
        address = null
        headsetHeard = false
        codeShown = true
        locksWhenAsked = null
        jumped = false
        super.onStop()
    }

    override fun onDestroy() {
        tracker.close()
        super.onDestroy()
    }

    /** The tracker's thread. */
    private fun frame(f: CameraFrame): Boolean {
        val key = session?.frame(f) ?: false
        if (debuggable && f.state == PairingSession.TRACKING) {
            // The world's up, turned into the camera's frame: the rotation
            // undone on (0, 1, 0).
            val (x, y, z, w) = f.rotation
            upInCamera = floatArrayOf(2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x))
        }
        return key
    }

    override fun onSensorChanged(event: SensorEvent) {
        gravity = event.values.clone()
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {}

    /**
     * A debug build's line a second for the check of the tracker (README.md,
     * "The tracker"). The last number is the angle between up as the
     * tracker's pose has it and up as the phone's gravity sensor has it.
     * Android's sensor frame is x to the screen's right, y to its top, z
     * out of it; the camera's is x to the phone's bottom, y to the
     * screen's right, z out of it.
     */
    private fun logCounts(s: PairingSession) {
        val c = s.counts
        val g = gravity
        val up = upInCamera
        var angle = Double.NaN
        if (g != null && up != null) {
            val length = sqrt(g[0] * g[0] + g[1] * g[1] + g[2] * g[2])
            val dot = (-g[1] * up[0] + g[0] * up[1] + g[2] * up[2]) / length
            angle = Math.toDegrees(acos(dot.coerceIn(-1f, 1f).toDouble()))
        }
        Log.d(TAG, "frames ${c.frames} tracking ${c.tracking} key ${c.keys} sent ${c.sent} epoch ${c.epoch} " +
            "lens ${c.intr?.joinToString(" ") { "%.1f".format(it) }} up off by %.2f degrees".format(angle))
        // The check of the picture (README.md, "The picture").
        val p = tracker.counts
        Log.d(TAG, "pictures decoded ${s.pictures.decoded.get()} passed over ${s.pictures.passedOver.get()} " +
            "key images ${p.keyImages} composed ${p.composed} unmatched ${p.unmatched} skipped ${p.skipped} " +
            "turned ${p.turned} age %.0f ms, most %.0f ms; image corner at ${p.topLeft?.joinToString(" ")}; ".format(
                p.age * 1000, p.oldest * 1000,
            ) + "code ${if (codeShown) "shown" else "away"} locks $locks " +
            "jumps ${s.jumps} shift %.0f mm".format(s.shift * 1000))
    }

    private companion object {
        const val TAG = "OnlookerPair"
        /** How often the screen asks the link where it stands, milliseconds. */
        const val STATE_INTERVAL_MS = 100L
    }
}
