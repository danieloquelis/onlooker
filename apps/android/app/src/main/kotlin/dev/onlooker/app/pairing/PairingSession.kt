package dev.onlooker.app.pairing

import android.os.Build
import android.os.SystemClock
import dev.onlooker.app.core.PhoneLink

/**
 * The phone's side of one pairing: a key, and the link listening with it.
 * The key is made anew for each session and is not kept. Call close when
 * done.
 */
class PairingSession(val profile: PhoneProfile?) : AutoCloseable {
    val key: String = SessionKey.make()
    private val link: PhoneLink = PhoneLink.open(now())

    init {
        link.setKey(key)
        // Without the lever the headset cannot place the lens, so a model
        // that is not known answers no hello. The lens's numbers follow
        // with the first camera frame.
        if (profile != null) link.setDetails(PhoneLink.Details(Build.MODEL, QR_MM, profile.leverMm, intr = null))
    }

    /** Takes the link's events, and says whether a headset is there. */
    fun headsetHeard(): Boolean {
        while (link.nextEvent(now()) != null) {
            // Nothing acts on them yet.
        }
        val state = link.state()
        return state.headsetKnown && !state.lost
    }

    override fun close() = link.close()

    /** The phone's clock, seconds: the one camera frames are stamped with. */
    private fun now(): Double = SystemClock.elapsedRealtimeNanos() / 1e9

    companion object {
        /** The code's width as drawn, millimetres (PROTOCOL.md, `s`). */
        const val QR_MM = 50f
    }
}
