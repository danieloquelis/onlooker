package dev.onlooker.app.recording

/**
 * Takes each finished picture, on the drawing thread: the headset's picture
 * over its camera image, or the plain camera image while no headset
 * picture comes. One picture for each key image at most.
 */
interface PictureSink {
    /**
     * `texture` holds the picture, `width` by `height`, as the camera took
     * it (landscape). `upright` has four pairs of texture coordinates, for
     * the corners bottom left, bottom right, top left, top right of a
     * drawing that shows the picture upright; `turned` says whether upright
     * swaps width and height. `time` is the camera image's time on the
     * phone's clock, seconds. The OpenGL context of the drawing thread is
     * current.
     */
    fun picture(texture: Int, width: Int, height: Int, upright: FloatArray, turned: Boolean, time: Double)

    /** The drawing thread's OpenGL context is going away, or has gone. */
    fun contextLost()
}

/**
 * Takes a recording's sound once it is mixed: `frames` samples for each
 * channel, 16 bits, the channels taking turns, the first at `position`
 * samples from the recording's zero. Positions follow one another without
 * holes.
 */
fun interface MixedSound {
    fun samples(position: Long, samples: ShortArray, frames: Int)
}
