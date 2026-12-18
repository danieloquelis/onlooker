package dev.onlooker.app

import android.content.pm.ApplicationInfo
import android.os.Build
import android.os.Bundle
import android.util.Log
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import dev.onlooker.app.core.OnlookerCore
import dev.onlooker.app.pairing.LocalAddress
import dev.onlooker.app.pairing.PairingScreen
import dev.onlooker.app.pairing.PairingSession
import dev.onlooker.app.pairing.PhoneProfile
import kotlinx.coroutines.delay

/** The app's one screen so far: the pairing code, and whether a headset has read it. */
class MainActivity : ComponentActivity() {
    private var session by mutableStateOf<PairingSession?>(null)
    private var address by mutableStateOf<String?>(null)
    private var problem by mutableStateOf<String?>(null)
    private var headsetHeard by mutableStateOf(false)
    private var localAddress: LocalAddress? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // The code sits at the centre of the display, so the window must
        // cover all of it: under the bars and around the camera's hole.
        enableEdgeToEdge()
        window.attributes.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        val footer = "Onlooker core ${OnlookerCore.version()}, protocol ${OnlookerCore.protocolVersion()}"
        val debuggable = applicationInfo.flags and ApplicationInfo.FLAG_DEBUGGABLE != 0
        setContent {
            val current = session
            val host = address
            val text = if (current != null && host != null)
                OnlookerCore.pairUrl(host, OnlookerCore.controlPort(), current.key, PairingSession.QR_MM)
            else null
            LaunchedEffect(current) {
                while (current != null) {
                    headsetHeard = current.headsetHeard()
                    delay(STATE_INTERVAL_MS)
                }
            }
            // For the check of what the code holds (README.md, "The pairing
            // screen"). The text has the key in it: debug builds only.
            LaunchedEffect(text) { if (debuggable && text != null) Log.d(TAG, "code $text") }
            val profile = current?.profile
            MaterialTheme(colorScheme = darkColorScheme()) {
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
                    placed = { left, top, width ->
                        if (debuggable) {
                            val bounds = windowManager.currentWindowMetrics.bounds
                            Log.d(TAG, "placed left $left top $top width $width in ${bounds.width()} by ${bounds.height()}")
                        }
                    },
                )
            }
        }
    }

    // The link has the protocol's ports while the screen is in front, and
    // gives them up when it is not.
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

    override fun onStop() {
        localAddress?.close()
        localAddress = null
        session?.close()
        session = null
        address = null
        headsetHeard = false
        super.onStop()
    }

    private companion object {
        const val TAG = "OnlookerPair"
        /** How often the screen asks the link where it stands, milliseconds. */
        const val STATE_INTERVAL_MS = 100L
    }
}
