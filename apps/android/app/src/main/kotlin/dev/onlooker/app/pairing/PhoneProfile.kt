package dev.onlooker.app.pairing

/**
 * What the app must know about a phone model that Android does not report
 * well enough: how wide its display is in millimetres (to draw the code at
 * its true size) and where the back camera's lens is relative to the
 * centre of the display (the lever, PROTOCOL.md `info`). A model not listed
 * cannot pair, rather than pair wrongly.
 *
 * Android reports a display's pixels per inch, but not exactly: on a Galaxy
 * S24 a code drawn from it came out 49.1 mm for 50.
 */
class PhoneProfile(
    /** What Build.MODEL starts with. */
    val model: String,
    val name: String,
    /** The display's lit area across the phone, millimetres. */
    val displayWidthMm: Double,
    /**
     * From the main camera's lens to the display's centre, millimetres, in
     * the wire's camera frame: x along the long side of the phone towards
     * its bottom, y to the right of the screen as its user sees it, z out
     * of the screen.
     */
    val leverMm: FloatArray,
) {
    companion object {
        /**
         * A model from its body, in millimetres: `width`, `length` and
         * `thickness`, and the centre of the main camera's lens measured on
         * the back, `lensFromSide` from the long edge nearest the camera
         * and `lensFromTop` from the top edge. The display is taken to be
         * centred on the front, and the lens to sit the phone's thickness
         * behind it. `displayWidth` comes from a code measured on the
         * screen: the display's pixels across, times the code's millimetres,
         * over the code's pixels.
         */
        fun fromBody(
            model: String, name: String, width: Double, length: Double, thickness: Double,
            displayWidth: Double, lensFromSide: Double, lensFromTop: Double,
        ) = PhoneProfile(
            model, name, displayWidth,
            floatArrayOf((length / 2 - lensFromTop).toFloat(), (lensFromSide - width / 2).toFloat(), thickness.toFloat()),
        )

        /**
         * Every model measured so far. The body's size is the maker's; the
         * rest is measured by hand on one phone. The Galaxy S24's display:
         * a code of 818 pixels measured 49.1 mm, on a display 1080 across.
         * Its main camera is the middle one of the three.
         */
        val known: List<PhoneProfile> = listOf(
            fromBody(
                "SM-S921", "Galaxy S24", width = 70.6, length = 147.0, thickness = 7.6,
                displayWidth = 1080 * 49.1 / 818, lensFromSide = 11.8, lensFromTop = 29.1,
            ),
        )

        fun of(model: String): PhoneProfile? = known.firstOrNull { model.startsWith(it.model) }
    }
}
