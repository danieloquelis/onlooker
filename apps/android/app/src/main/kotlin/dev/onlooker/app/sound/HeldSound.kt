package dev.onlooker.app.sound

/**
 * Sound that came before a recording's zero was known, in the order it
 * came. Only the last `keep` seconds are held: a piece whose time is more
 * than that before the newest piece's is let go. Uses no Android class.
 * From one thread at a time.
 */
class HeldSound<T>(private val keep: Double) {
    private class Piece<T>(val time: Double, val item: T)

    private val pieces = ArrayList<Piece<T>>()

    val size: Int get() = pieces.size

    /** Holds `item`, whose first sample is heard at `time` (seconds). */
    fun add(time: Double, item: T) {
        pieces.add(Piece(time, item))
        pieces.removeAll { time - it.time > keep }
    }

    /** Everything held, oldest arrival first. Nothing is held afterwards. */
    fun take(): List<T> {
        val items = pieces.map { it.item }
        pieces.clear()
        return items
    }
}
