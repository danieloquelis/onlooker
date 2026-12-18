package dev.onlooker.app.session

import android.content.Context
import dev.onlooker.app.pairing.SessionKey

/**
 * What the app keeps between runs, in its own private storage: the
 * pairing's key, how far the person got through the first screens, and
 * their choices in Settings.
 *
 * The key is made once and kept while the app is installed, so a headset
 * that has it finds the phone again (PROTOCOL.md, "Keeping a pairing").
 * The tracker's map is not kept: ARCore cannot save one. A new run of the
 * app is a new world, and the headset must see the code again.
 */
class Kept(context: Context) {
    private val prefs = context.applicationContext.getSharedPreferences("onlooker", Context.MODE_PRIVATE)

    val key: String
        get() = prefs.getString(KEY, null) ?: SessionKey.make().also { prefs.edit().putString(KEY, it).apply() }

    var welcomed: Boolean
        get() = prefs.getBoolean(WELCOMED, false)
        set(value) = prefs.edit().putBoolean(WELCOMED, value).apply()

    var onboarded: Boolean
        get() = prefs.getBoolean(ONBOARDED, false)
        set(value) = prefs.edit().putBoolean(ONBOARDED, value).apply()

    /** The name of the chosen quality; null: none chosen yet. */
    var quality: String?
        get() = prefs.getString(QUALITY, null)
        set(value) = prefs.edit().putString(QUALITY, value).apply()

    /** The name of the chosen sound sources; null: none chosen yet. */
    var sound: String?
        get() = prefs.getString(SOUND, null)
        set(value) = prefs.edit().putString(SOUND, value).apply()

    /** The microphone has been asked for once, so the system may no longer show its question. */
    var microphoneAsked: Boolean
        get() = prefs.getBoolean(MICROPHONE_ASKED, false)
        set(value) = prefs.edit().putBoolean(MICROPHONE_ASKED, value).apply()

    var cameraAsked: Boolean
        get() = prefs.getBoolean(CAMERA_ASKED, false)
        set(value) = prefs.edit().putBoolean(CAMERA_ASKED, value).apply()

    private companion object {
        const val KEY = "key"
        const val WELCOMED = "welcomed"
        const val ONBOARDED = "onboarded"
        const val QUALITY = "quality"
        const val SOUND = "sound"
        const val MICROPHONE_ASKED = "microphoneAsked"
        const val CAMERA_ASKED = "cameraAsked"
    }
}
