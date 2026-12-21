package dev.onlooker.app.sound

/** Whose sound a recording takes (DESIGN.md, "Sound"). */
enum class SoundSources {
    BOTH,
    HEADSET,
    PHONE;

    /** The headset app's sound is taken. */
    val headset: Boolean get() = this != PHONE

    /** The phone's microphone is taken. */
    val phone: Boolean get() = this != HEADSET
}
