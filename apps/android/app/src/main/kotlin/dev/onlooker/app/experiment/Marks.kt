package dev.onlooker.app.experiment

/**
 * The ARCore experiment's pass marks, written before the first run. Each
 * says what it rests on. The iPhone's figures are in docs/DESIGN.md and
 * apps/ios/OnlookerKit/Sources/OnlookerKit/Tuning.swift.
 */
object Marks {
    /** Key images are 30 a second (DESIGN.md, "How one frame travels"): the camera must give at least that. */
    const val FRAMES_A_SECOND_MIN = 29.0

    /** The headset reads the key images' rhythm from the poses' times. Nine in ten steps within this of the middle step, ms. */
    const val STEP_WAVER_MS = 1.0

    /**
     * How long after it was taken a frame reaches the app, ms, 95 in 100.
     * The iPhone 15 Pro: 41. The phone keeps 0.8 s of key images, so this
     * mark is not a limit of the method: it is twice the iPhone's and a half.
     */
    const val AGE_MS_MAX = 100.0

    /** A phone standing still: turn from one frame to the next, degrees, 95 in 100. The iPhone on a tripod stays under it (Tuning.turnWorthUndoing). */
    const val STILL_TURN_DEGREES = 0.005

    /** A phone standing still: farthest from its mean place, mm. Chosen: under the alignment's leftover error on the iPhone (5.9 mm). */
    const val STILL_WANDER_MM = 5.0

    /** A phone standing still: farthest turn from where it began, degrees. Chosen: a sixth of the heading's doubt (1.2 degrees). */
    const val STILL_TURN_WANDER_DEGREES = 0.2

    /** A step bigger than this from one frame to the next is the tracker correcting its map (Tuning.trackingJumpMetres). None while still. */
    const val JUMP_MM = 20.0

    /** Carried around and put back: how far from where it stood the time before, mm and degrees. Chosen: the still mode allows re-pairing, so this is to know, with a loose mark. */
    const val RETURN_MM = 30.0
    const val RETURN_DEGREES = 0.5

    /** Depth: the share of the image with a distance. Chosen. */
    const val DEPTH_SHARE_MIN = 0.8

    /** Depth: new images a second. Chosen: the iPhone gives depth with every key image (30); a third of that. */
    const val DEPTH_A_SECOND_MIN = 10.0
}
