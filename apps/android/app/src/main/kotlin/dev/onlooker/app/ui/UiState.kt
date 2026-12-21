package dev.onlooker.app.ui

import android.graphics.Bitmap

// What the screens draw from. Plain values: the screens hold no session.

/** Where one permission stands. */
enum class Permission { NOT_ASKED, ALLOWED, DENIED }

/** The permissions the first-launch screen asks for. */
data class PermissionsState(val camera: Permission, val microphone: Permission) {
    /** Filming needs the camera only. */
    val canContinue: Boolean get() = camera == Permission.ALLOWED
}

/** The link to the headset. */
enum class LinkState { NO_NETWORK, WAITING, CONNECTED, RECEIVING }

/** Where the headset says its pairing stands. UNKNOWN when it does not say. */
enum class HeadsetPairing { UNKNOWN, WAITING, LINING_UP, LOCKED }

/** What the camera screen is doing. */
enum class Stage { CODE, FINDING_ROOM, HEADSET_AWAY, NOT_LINED_UP, CONNECTING, RECEIVING }

/** The colour family of the pairing screen's status dot. */
enum class StatusTone { WARNING, BRAND, LIVE }

/** The pairing screen's status line: its words, its dot, and whether the dot pulses. */
data class PairingStatus(val text: String, val tone: StatusTone, val pulses: Boolean)

/**
 * The pairing screen.
 *
 * `codeText` is what the code holds, or null when there is none to show.
 * `displayWidthMm` is the display's width across, from the phone's profile.
 * `linedUp` is true once pairing again has locked on the headset.
 * `cameraCantSee` is true when tracking has been poor for a while.
 */
data class PairingState(
    val codeText: String?,
    val displayWidthMm: Double,
    val link: LinkState,
    val headset: HeadsetPairing,
    val isPairingAgain: Boolean,
    val linedUp: Boolean,
    val cameraCantSee: Boolean,
    val showDone: Boolean,
) {
    /** The status line. The first rule that holds gives the words. */
    fun status(): PairingStatus {
        val paired = link == LinkState.CONNECTED || link == LinkState.RECEIVING
        val text = when {
            link == LinkState.NO_NETWORK -> "Join a Wi-Fi network"
            linedUp -> "Lined up"
            cameraCantSee -> "The camera can't see enough"
            paired && headset == HeadsetPairing.LINING_UP -> "Lining up · hold still"
            paired && headset == HeadsetPairing.LOCKED && isPairingAgain -> "Waiting for the headset to see the code"
            paired && headset != HeadsetPairing.UNKNOWN -> "Headset found · hold still"
            link == LinkState.WAITING -> "Looking for the headset"
            link == LinkState.CONNECTED -> "Headset found · hold still"
            else -> "Headset found"
        }
        val tone = when {
            cameraCantSee || link == LinkState.NO_NETWORK -> StatusTone.WARNING
            link == LinkState.WAITING -> StatusTone.BRAND
            else -> StatusTone.LIVE
        }
        val pulses = (link == LinkState.WAITING || headset == HeadsetPairing.LINING_UP) && !cameraCantSee && !linedUp
        return PairingStatus(text, tone, pulses)
    }
}

enum class CaptureMode { PHOTO, VIDEO }

/** The one banner under the camera screen's top bar. */
enum class Banner { NONE, LOST_PLACE, NOT_LINED_UP, HEADSET_AWAY }

/**
 * The camera screen.
 *
 * `receiving` is true while the headset's pictures arrive. `dropped` is the
 * count of pictures dropped in this recording. `lastItem` is the newest
 * photo or video's thumbnail. `flash` is true for the moment a photo is taken.
 */
data class CameraState(
    val stage: Stage,
    val receiving: Boolean,
    val picturesASecond: Int,
    val delayMs: Int,
    val mode: CaptureMode,
    val isRecording: Boolean,
    val recordingSeconds: Int,
    val dropped: Int,
    val banner: Banner,
    val lastItem: Bitmap?,
    val flash: Boolean,
)

enum class Quality { STANDARD, HIGH }

/** Whose sound goes into a video. */
enum class SoundChoice {
    BOTH, HEADSET, PHONE;

    /** The phone's microphone is one of the sources. */
    val usesPhone: Boolean get() = this != HEADSET
}

data class SettingsState(
    val headset: LinkState,
    val quality: Quality,
    val sound: SoundChoice,
    val camera: Permission,
    val microphone: Permission,
    val appVersion: String,
    val coreVersion: String,
    val phone: String,
) {
    /** The sound chosen includes the phone, and the phone's microphone is refused. */
    val phoneSoundIsOff: Boolean get() = sound.usesPhone && microphone == Permission.DENIED
}

/** One photo or video in the library. `dateText` is its date, ready to show. */
data class LibraryItemUi(val id: String, val isVideo: Boolean, val dateText: String, val thumbnail: Bitmap?)

enum class LibraryFilter { ALL, PHOTOS, VIDEOS }
