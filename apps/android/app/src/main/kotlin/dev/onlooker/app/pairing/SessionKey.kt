package dev.onlooker.app.pairing

import java.security.SecureRandom

/**
 * The key in the pairing code: the headset and the phone make their cipher
 * keys from it (PROTOCOL.md, "Version 1"). 16 letters and digits from the
 * system's random source.
 */
object SessionKey {
    private const val ALPHABET = "abcdefghijklmnopqrstuvwxyz0123456789"
    private const val LENGTH = 16

    fun make(): String {
        val random = SecureRandom()
        return String(CharArray(LENGTH) { ALPHABET[random.nextInt(ALPHABET.length)] })
    }
}
