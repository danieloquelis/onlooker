package dev.onlooker.app

import android.Manifest
import android.content.Intent
import android.content.pm.ApplicationInfo
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.net.Uri
import android.os.Bundle
import android.provider.Settings
import android.util.Log
import android.view.WindowManager
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.viewinterop.AndroidView
import androidx.lifecycle.lifecycleScope
import dev.onlooker.app.core.OnlookerCore
import dev.onlooker.app.core.PhoneLink
import dev.onlooker.app.media.MediaItem
import dev.onlooker.app.pairing.LocalAddress
import dev.onlooker.app.pairing.PairingSession
import dev.onlooker.app.picture.PeopleInFront
import dev.onlooker.app.session.Kept
import dev.onlooker.app.session.LiveSession
import dev.onlooker.app.sound.SoundSources
import dev.onlooker.app.tracking.CameraFrame
import dev.onlooker.app.tracking.PhoneClock
import dev.onlooker.app.tracking.TrackerView
import dev.onlooker.app.ui.Banner
import dev.onlooker.app.ui.CameraState
import dev.onlooker.app.ui.CaptureMode
import dev.onlooker.app.ui.HeadsetPairing
import dev.onlooker.app.ui.LibraryFilter
import dev.onlooker.app.ui.LibraryItemUi
import dev.onlooker.app.ui.LinkState
import dev.onlooker.app.ui.PairingState
import dev.onlooker.app.ui.Permission
import dev.onlooker.app.ui.PermissionsState
import dev.onlooker.app.ui.Quality
import dev.onlooker.app.ui.SettingsState
import dev.onlooker.app.ui.SoundChoice
import dev.onlooker.app.ui.Stage
import dev.onlooker.app.ui.screens.CameraOverlay
import dev.onlooker.app.ui.screens.CameraRefusedScreen
import dev.onlooker.app.ui.screens.LibraryScreen
import dev.onlooker.app.ui.screens.MessageScreen
import dev.onlooker.app.ui.screens.PairingOverlay
import dev.onlooker.app.ui.screens.PermissionsScreen
import dev.onlooker.app.ui.screens.SettingsScreen
import dev.onlooker.app.ui.screens.ViewerScreen
import dev.onlooker.app.ui.screens.WelcomeScreen
import dev.onlooker.app.ui.theme.Glyph
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.text.DateFormat
import java.util.Date
import kotlin.math.acos
import kotlin.math.sqrt

/**
 * The app's screens: the first ones (welcome, permissions), then the
 * camera with the headset's pictures over it, the pairing code in front
 * until the headset is lined up, and settings, the library and its viewer
 * over that. The session behind them outlives this activity.
 */
class MainActivity : ComponentActivity(), SensorEventListener {
    private lateinit var kept: Kept
    private lateinit var tracker: TrackerView
    private var live by mutableStateOf<LiveSession?>(null)
    private var startProblem by mutableStateOf<String?>(null)
    private var address by mutableStateOf<String?>(null)
    private var localAddress: LocalAddress? = null
    private var debuggable = false

    private var welcomed by mutableStateOf(false)
    private var onboarded by mutableStateOf(false)
    private var camera by mutableStateOf(Permission.NOT_ASKED)
    private var microphone by mutableStateOf(Permission.NOT_ASKED)

    private enum class Sheet { NONE, SETTINGS, LIBRARY, VIEWER }

    private var sheet by mutableStateOf(Sheet.NONE)
    private var status by mutableStateOf<LiveSession.Status?>(null)
    private var pairingAgain by mutableStateOf(false)
    private var linedUp by mutableStateOf(false)
    private var mode by mutableStateOf(CaptureMode.VIDEO)
    private var flash by mutableStateOf(false)
    private var lastItem by mutableStateOf<Bitmap?>(null)
    private var quality by mutableStateOf(Quality.STANDARD)
    private var sound by mutableStateOf(SoundChoice.BOTH)

    private var items by mutableStateOf<List<MediaItem>>(emptyList())
    private var thumbnails by mutableStateOf<Map<String, Bitmap>>(emptyMap())
    private var filter by mutableStateOf(LibraryFilter.ALL)
    private var viewed by mutableStateOf<MediaItem?>(null)
    private var viewedPhoto by mutableStateOf<Bitmap?>(null)
    private var toast by mutableStateOf<String?>(null)

    // Granted: onResume follows and starts the tracker.
    private val askForCamera = registerForActivityResult(ActivityResultContracts.RequestPermission()) {
        kept.cameraAsked = true
        readPermissions()
    }
    private val askForMicrophone = registerForActivityResult(ActivityResultContracts.RequestPermission()) {
        kept.microphoneAsked = true
        readPermissions()
        live?.let { it.choose(it.sources) }
    }

    // For the debug build's check of the tracker's axes. Written by the
    // sensor's thread and the tracker's.
    @Volatile private var gravity: FloatArray? = null
    @Volatile private var upInCamera: FloatArray? = null

    private val filming: Boolean get() = welcomed && onboarded && camera == Permission.ALLOWED && live?.profile != null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // The code sits at the centre of the display, so the window must
        // cover all of it: under the bars and around the camera's hole.
        enableEdgeToEdge()
        window.attributes.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        debuggable = applicationInfo.flags and ApplicationInfo.FLAG_DEBUGGABLE != 0
        kept = Kept(this)
        // A trial, before the session answers its first hello: people in
        // front of content (README.md, "People in front of content").
        PeopleInFront.set(intent.getStringExtra("people"))
        welcomed = kept.welcomed
        onboarded = kept.onboarded
        readPermissions()
        try {
            live = session ?: LiveSession(this, kept).also { session = it }
        } catch (e: java.io.IOException) {
            startProblem = "Could not listen for the headset. Another app may be using its ports."
        }
        live?.let {
            quality = Quality.valueOf(it.quality.name)
            sound = SoundChoice.valueOf(it.sources.name)
        }
        tracker = TrackerView(this, { live?.pairing?.pictures }, ::frame)
        // A start option for comparing: the pose is not held while the phone
        // stands still (README.md, "Standing still").
        tracker.holdOn = intent.getStringExtra("hold") != "off"
        live?.let {
            tracker.sink = it.sinks
            tracker.onShown = it.shown::add
            it.pictureCounts = tracker.counts
        }
        refreshLastItem()
        setContent { Screens() }
    }

    @androidx.compose.runtime.Composable
    private fun Screens() {
        val current = live
        val problem = startProblem
        when {
            problem != null -> return MessageScreen(Glyph.ALERT, "Can't start", problem)
            current == null -> return
            !welcomed -> return WelcomeScreen(onStart = {
                kept.welcomed = true
                welcomed = true
            })
            !onboarded || camera == Permission.NOT_ASKED -> return PermissionsScreen(
                PermissionsState(camera, microphone),
                onAllowCamera = { askForCamera.launch(Manifest.permission.CAMERA) },
                onAllowMicrophone = { askForMicrophone.launch(Manifest.permission.RECORD_AUDIO) },
                onOpenSettings = ::openSystemSettings,
                onContinue = {
                    kept.onboarded = true
                    onboarded = true
                    startTracker()
                },
            )
            camera == Permission.DENIED -> return CameraRefusedScreen(onOpenSettings = ::openSystemSettings)
            current.profile == null -> return MessageScreen(
                Glyph.PHONE, "This phone isn't supported yet",
                "Onlooker needs this phone's screen size and camera position to line the headset's content up, " +
                    "and it doesn't know them yet.",
            )
        }
        current!!

        LaunchedEffect(current) {
            var ticks = 0
            while (true) {
                if (current.cleanMapAsked()) tracker.cleanMap()
                val now = PhoneClock.now()
                status = current.status(now, tracker.shownAt)
                pairingAgain = current.pairAgain.asked
                linedUp = current.pairAgain.linedUp
                tracker.problem?.let { startProblem = it }
                if (debuggable && ++ticks % (1000 / STATE_INTERVAL_MS).toInt() == 0) logCounts(current)
                delay(STATE_INTERVAL_MS)
            }
        }
        // The microphone is asked for once, the first time the camera
        // comes up with the phone's sound chosen.
        LaunchedEffect(Unit) {
            if (current.sources.phone && microphone == Permission.NOT_ASKED)
                askForMicrophone.launch(Manifest.permission.RECORD_AUDIO)
        }

        val s = status
        val host = address
        val text = if (host != null)
            OnlookerCore.pairUrl(host, OnlookerCore.controlPort(), current.pairing.key, PairingSession.QR_MM)
        else null
        // For the check of what the code holds (README.md, "The pairing
        // screen"). The text has the key in it: debug builds only.
        LaunchedEffect(text) { if (debuggable && text != null) Log.d(TAG, "code $text") }

        val stage = s?.stage ?: PhoneLink.Stage.CODE
        val showsCode = stage == PhoneLink.Stage.CODE || pairingAgain
        LaunchedEffect(showsCode) { current.log?.write("code", "shown" to showsCode) }
        val link = s?.link
        val receiving = stage == PhoneLink.Stage.RECEIVING
        val linkState = when {
            host == null -> LinkState.NO_NETWORK
            link == null || !link.headsetKnown || link.lost -> LinkState.WAITING
            receiving -> LinkState.RECEIVING
            else -> LinkState.CONNECTED
        }

        BackHandler(sheet != Sheet.NONE || pairingAgain) {
            when (sheet) {
                Sheet.VIEWER -> closeViewer()
                Sheet.NONE -> current.pairAgain.done()
                else -> sheet = Sheet.NONE
            }
        }

        Box(Modifier.fillMaxSize()) {
            AndroidView({ tracker }, Modifier.fillMaxSize())
            // Under a sheet the camera's controls are not there to be tapped.
            if (sheet != Sheet.NONE) Unit else if (showsCode) PairingOverlay(
                PairingState(
                    codeText = text,
                    displayWidthMm = current.profile?.displayWidthMm ?: 1.0,
                    link = linkState,
                    headset = when {
                        link == null || !link.pairingKnown -> HeadsetPairing.UNKNOWN
                        link.pairing == LiveSession.LOCKED -> HeadsetPairing.LOCKED
                        link.pairing == LiveSession.LINING_UP -> HeadsetPairing.LINING_UP
                        else -> HeadsetPairing.WAITING
                    },
                    isPairingAgain = pairingAgain,
                    linedUp = linedUp,
                    cameraCantSee = s?.cameraCantSee ?: false,
                    showDone = pairingAgain && stage != PhoneLink.Stage.CODE,
                ),
                lastItem = lastItem,
                onDone = { current.pairAgain.done() },
                onLibrary = ::openLibrary,
                onSettings = { sheet = Sheet.SETTINGS },
            ) else CameraOverlay(
                CameraState(
                    stage = Stage.valueOf(stage.name),
                    receiving = receiving,
                    picturesASecond = s?.picturesASecond ?: 0,
                    delayMs = s?.delayMs ?: 0,
                    mode = mode,
                    isRecording = s?.recording ?: false,
                    recordingSeconds = s?.recordingSeconds ?: 0,
                    dropped = s?.dropped ?: 0,
                    banner = when {
                        s?.lostPlace == true -> Banner.LOST_PLACE
                        stage == PhoneLink.Stage.NOT_LINED_UP -> Banner.NOT_LINED_UP
                        stage == PhoneLink.Stage.HEADSET_AWAY -> Banner.HEADSET_AWAY
                        else -> Banner.NONE
                    },
                    lastItem = lastItem,
                    flash = flash,
                ),
                onPairAgain = { current.askToPairAgain() },
                onDismissBanner = { current.dismissLostPlace() },
                onMode = { mode = it },
                onShutter = { shutter(current) },
                onLibrary = ::openLibrary,
                onSettings = { sheet = Sheet.SETTINGS },
            )

            when (sheet) {
                Sheet.SETTINGS -> SettingsScreen(
                    SettingsState(
                        headset = linkState, quality = quality, sound = sound, camera = camera, microphone = microphone,
                        appVersion = packageManager.getPackageInfo(packageName, 0).versionName ?: "",
                        coreVersion = OnlookerCore.version(),
                        phone = current.profile?.name ?: android.os.Build.MODEL,
                    ),
                    onPairAgain = {
                        sheet = Sheet.NONE
                        current.askToPairAgain()
                    },
                    onQuality = {
                        quality = it
                        current.choose(dev.onlooker.app.recording.Quality.valueOf(it.name))
                    },
                    onSound = {
                        sound = it
                        current.choose(SoundSources.valueOf(it.name))
                        if (it.usesPhone && microphone == Permission.NOT_ASKED)
                            askForMicrophone.launch(Manifest.permission.RECORD_AUDIO)
                    },
                    onOpenSystemSettings = ::openSystemSettings,
                    onDone = { sheet = Sheet.NONE },
                )
                Sheet.LIBRARY -> LibraryScreen(
                    items = items.filter {
                        filter == LibraryFilter.ALL || (filter == LibraryFilter.VIDEOS) == it.isVideo
                    }.map { LibraryItemUi(it.file.name, it.isVideo, dateText(it), thumbnails[it.file.name]) },
                    filter = filter,
                    onFilter = { filter = it },
                    onOpen = { chosen -> items.firstOrNull { it.file.name == chosen.id }?.let(::openViewer) },
                    onDone = {
                        sheet = Sheet.NONE
                        refreshLastItem()
                    },
                )
                Sheet.VIEWER -> viewed?.let { item ->
                    ViewerScreen(
                        LibraryItemUi(item.file.name, item.isVideo, dateText(item), null),
                        photo = viewedPhoto,
                        videoUri = if (item.isVideo) Uri.fromFile(item.file) else null,
                        toast = toast,
                        onClose = ::closeViewer,
                        onShare = { startActivity(current.library.shareIntent(this@MainActivity, item)) },
                        onSave = { save(current, item) },
                        onDelete = {
                            current.library.delete(item)
                            closeViewer()
                        },
                    )
                }
                Sheet.NONE -> {}
            }
        }
    }

    private fun shutter(current: LiveSession) {
        if (current.recording) {
            current.stopRecording { refreshLastItem() }
        } else if (mode == CaptureMode.VIDEO) {
            current.startRecording()
        } else {
            flash = true
            lifecycleScope.launch {
                delay(FLASH_MS)
                flash = false
            }
            current.takePhoto { refreshLastItem() }
        }
    }

    private fun dateText(item: MediaItem): String =
        DateFormat.getDateTimeInstance(DateFormat.MEDIUM, DateFormat.SHORT).format(Date(item.date))

    private fun refreshLastItem() {
        val library = live?.library ?: return
        lifecycleScope.launch {
            lastItem = withContext(Dispatchers.IO) { library.list().firstOrNull()?.let { library.thumbnail(it, LAST_ITEM_PIXELS) } }
        }
    }

    private fun openLibrary() {
        val library = live?.library ?: return
        sheet = Sheet.LIBRARY
        lifecycleScope.launch {
            val listed = withContext(Dispatchers.IO) { library.list() }
            items = listed
            thumbnails = thumbnails.filterKeys { name -> listed.any { it.file.name == name } }
            for (item in listed) {
                if (item.file.name in thumbnails) continue
                val made = withContext(Dispatchers.IO) { library.thumbnail(item, GRID_PIXELS) } ?: continue
                thumbnails = thumbnails + (item.file.name to made)
            }
        }
    }

    private fun openViewer(item: MediaItem) {
        val library = live?.library ?: return
        viewed = item
        viewedPhoto = null
        toast = null
        sheet = Sheet.VIEWER
        if (!item.isVideo) lifecycleScope.launch {
            viewedPhoto = withContext(Dispatchers.IO) { library.thumbnail(item, VIEWER_PIXELS) }
        }
    }

    private fun closeViewer() {
        viewed = null
        viewedPhoto = null
        openLibrary()
    }

    private fun save(current: LiveSession, item: MediaItem) {
        lifecycleScope.launch {
            val saved = withContext(Dispatchers.IO) { current.library.saveToGallery(this@MainActivity, item) }
            toast = if (saved) "Saved to gallery" else "Couldn't save to gallery"
            delay(TOAST_MS)
            toast = null
        }
    }

    private fun openSystemSettings() {
        startActivity(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", packageName, null)))
    }

    // Android does not say whether a permission was refused or never asked
    // for, so the app keeps that itself.
    private fun readPermissions() {
        fun of(name: String, asked: Boolean) = when {
            checkSelfPermission(name) == PackageManager.PERMISSION_GRANTED -> Permission.ALLOWED
            asked -> Permission.DENIED
            else -> Permission.NOT_ASKED
        }
        camera = of(Manifest.permission.CAMERA, kept.cameraAsked)
        microphone = of(Manifest.permission.RECORD_AUDIO, kept.microphoneAsked)
    }

    private fun startTracker() {
        if (!filming) return
        tracker.start()
        if (debuggable) getSystemService(SensorManager::class.java).let {
            it.registerListener(this, it.getDefaultSensor(Sensor.TYPE_GRAVITY), SensorManager.SENSOR_DELAY_UI)
        }
    }

    // The link keeps listening while the app is at the back, so a headset
    // that has the key finds the phone again. The tracker has the camera
    // only while the screen is in front.
    override fun onStart() {
        super.onStart()
        localAddress = LocalAddress(this) { runOnUiThread { address = it } }
        live?.front()
    }

    override fun onResume() {
        super.onResume()
        readPermissions()
        startTracker()
    }

    override fun onPause() {
        getSystemService(SensorManager::class.java).unregisterListener(this)
        tracker.stop()
        super.onPause()
    }

    override fun onStop() {
        localAddress?.close()
        localAddress = null
        address = null
        live?.behind { refreshLastItem() }
        super.onStop()
    }

    override fun onDestroy() {
        tracker.sink = null
        tracker.onShown = null
        tracker.close()
        // The tracker's map goes with it.
        live?.pairing?.trackerClosed()
        super.onDestroy()
    }

    /** The tracker's thread. */
    private fun frame(f: CameraFrame): Boolean {
        val key = live?.frame(f) ?: false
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
    private fun logCounts(live: LiveSession) {
        val s = live.pairing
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
        val st = status
        Log.d(TAG, "pictures decoded ${s.pictures.decoded.get()} passed over ${s.pictures.passedOver.get()} " +
            "key images ${p.keyImages} composed ${p.composed} unmatched ${p.unmatched} skipped ${p.skipped} " +
            "turned ${p.turned} age %.0f ms, most %.0f ms; image corner at ${p.topLeft?.joinToString(" ")}; ".format(
                p.age * 1000, p.oldest * 1000,
            ) + "stage ${st?.stage} locks ${st?.link?.pairings} jumps ${s.jumps} shift %.0f mm; ".format(s.shift * 1000) +
            "recording ${st?.recording} dropped ${st?.dropped} sound ${st?.link?.soundPackets}")
        if (PeopleInFront.on) Log.d(TAG, "people: masks ${p.masks}, key images without ${p.unmasked}; pictures with a mask " +
            "${p.withPeople}, without ${p.withoutPeople}; head told ${s.pictures.wearers.get()} times, last %.2f m".format(
                s.pictures.lastWearer,
            ))
    }

    private companion object {
        const val TAG = "OnlookerPair"

        /** The session, for as long as the process lives: it outlives the activity. */
        var session: LiveSession? = null

        /** How often the screen asks the session where it stands, milliseconds. */
        const val STATE_INTERVAL_MS = 100L

        /** How long a photo's white flash stays, milliseconds: the iPhone app's number. */
        const val FLASH_MS = 120L

        /** How long a notice in the viewer stays, milliseconds: the iPhone app's number. */
        const val TOAST_MS = 2000L

        /** Thumbnails' longest sides, pixels: the bar's button, the grid's cells, the viewer's photo. */
        const val LAST_ITEM_PIXELS = 162
        const val GRID_PIXELS = 360
        const val VIEWER_PIXELS = 2048
    }
}
