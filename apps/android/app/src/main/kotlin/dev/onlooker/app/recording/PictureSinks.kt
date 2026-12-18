package dev.onlooker.app.recording

/**
 * Hands each finished picture to the photo taker and to the recorder of
 * the take that is running. Both may be set or cleared from any thread;
 * a picture that is being handed over when one changes still goes to the
 * old one.
 */
class PictureSinks : PictureSink {
    @Volatile var photos: PictureSink? = null
    @Volatile var recorder: PictureSink? = null

    override fun picture(texture: Int, width: Int, height: Int, upright: FloatArray, turned: Boolean, time: Double) {
        photos?.picture(texture, width, height, upright, turned, time)
        recorder?.picture(texture, width, height, upright, turned, time)
    }

    override fun contextLost() {
        photos?.contextLost()
        recorder?.contextLost()
    }
}
