package dev.onlooker.app.picture

import android.content.Context
import android.graphics.Bitmap
import android.media.Image
import android.os.SystemClock
import com.google.mediapipe.framework.image.BitmapImageBuilder
import com.google.mediapipe.framework.image.ByteBufferExtractor
import com.google.mediapipe.tasks.core.BaseOptions
import com.google.mediapipe.tasks.core.Delegate
import com.google.mediapipe.tasks.vision.core.RunningMode
import com.google.mediapipe.tasks.vision.imagesegmenter.ImageSegmenter
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Finds the people in one camera image: MediaPipe's image segmenter with
 * Google's selfie model (assets/selfie_segmenter.tflite), on the graphics
 * chip or the processor.
 *
 * The model wants the person upright, and the back camera's image is on
 * its side in a phone held upright. So the image goes to the model after a
 * quarter turn clockwise, at half its size, and the mask is of that turned
 * picture: its x runs against the image's y, its y along the image's x.
 *
 * Made, used and closed on one thread: MediaPipe's segmenter is that
 * thread's, and the buffers here are used again for each image.
 */
class PersonSegmenter(private val context: Context, private val onGraphicsChip: Boolean = true) : AutoCloseable {
    /** The model's sureness of a person at each place, 0 to 255, rows from the top. */
    class Mask(val bytes: ByteBuffer, val width: Int, val height: Int)

    /** The last mask's time in its parts, milliseconds: the model's picture, the model, reading the mask out. */
    var pictureMs = 0.0
        private set
    var modelMs = 0.0
        private set
    var readMs = 0.0
        private set

    /** How many masks the model gives for one image; the last is the person. 0 until the first image. */
    var masksGiven = 0
        private set

    private var segmenter: ImageSegmenter? = null
    private var upright: Bitmap? = null
    private var argb = IntArray(0)
    private var planeY = ByteArray(0)
    private var planeU = ByteArray(0)
    private var planeV = ByteArray(0)
    private var sureness = FloatArray(0)

    /**
     * The mask of `image` (YUV 4:2:0, as ARCore's camera gives it).
     * `timeMs` is the image's time in milliseconds on any clock: the model
     * runs as on video and wants each image later than the one before.
     */
    fun mask(image: Image, timeMs: Long): Mask {
        val model = segmenter ?: ImageSegmenter.createFromOptions(
            context,
            ImageSegmenter.ImageSegmenterOptions.builder()
                .setBaseOptions(
                    BaseOptions.builder().setModelAssetPath(MODEL)
                        .setDelegate(if (onGraphicsChip) Delegate.GPU else Delegate.CPU).build(),
                )
                .setRunningMode(RunningMode.VIDEO)
                .setOutputConfidenceMasks(true).setOutputCategoryMask(false)
                .build(),
        ).also { segmenter = it }
        val began = SystemClock.elapsedRealtimeNanos()
        val picture = BitmapImageBuilder(uprightHalf(image)).build()
        val pictured = SystemClock.elapsedRealtimeNanos()
        val result = model.segmentForVideo(picture, timeMs)
        val segmented = SystemClock.elapsedRealtimeNanos()
        val masks = result.confidenceMasks().get()
        masksGiven = masks.size
        val person = masks[masks.size - 1]
        val count = person.width * person.height
        if (sureness.size != count) sureness = FloatArray(count)
        ByteBufferExtractor.extract(person).order(ByteOrder.nativeOrder()).asFloatBuffer().get(sureness, 0, count)
        val bytes = ByteArray(count)
        for (i in 0 until count) bytes[i] = (sureness[i] * 255f).toInt().coerceIn(0, 255).toByte()
        // A buffer of its own: the mask goes to another thread while the next is made.
        val mask = Mask(ByteBuffer.allocateDirect(count).apply { put(bytes); position(0) }, person.width, person.height)
        val read = SystemClock.elapsedRealtimeNanos()
        pictureMs = (pictured - began) / 1e6
        modelMs = (segmented - pictured) / 1e6
        readMs = (read - segmented) / 1e6
        return mask
    }

    /**
     * The camera image as an upright picture of half the size: every second
     * pixel, turned a quarter clockwise. Rows and pixels are stepped by the
     * strides the image gives. The colours are BT.601's, video range.
     */
    private fun uprightHalf(image: Image): Bitmap {
        val w = image.height / 2
        val h = image.width / 2
        if (argb.size != w * h || upright == null) {
            argb = IntArray(w * h)
            upright = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
        }
        val yPlane = image.planes[0]
        val uPlane = image.planes[1]
        val vPlane = image.planes[2]
        val yRow = yPlane.rowStride
        val yStep = yPlane.pixelStride
        val cRow = uPlane.rowStride
        val cStep = uPlane.pixelStride
        // The planes whole, into arrays: reading a buffer one byte at a time is many times slower.
        planeY = whole(yPlane.buffer, planeY)
        planeU = whole(uPlane.buffer, planeU)
        planeV = whole(vPlane.buffer, planeV)
        val ys = planeY
        val us = planeU
        val vs = planeV
        val last = image.height - 1
        for (oy in 0 until h) {
            val sx = 2 * oy
            for (ox in 0 until w) {
                val sy = last - 2 * ox
                val y = (ys[sy * yRow + sx * yStep].toInt() and 0xff) - 16
                val c = (sy / 2) * cRow + (sx / 2) * cStep
                val u = (us[c].toInt() and 0xff) - 128
                val v = (vs[c].toInt() and 0xff) - 128
                val r = ((298 * y + 409 * v + 128) shr 8).coerceIn(0, 255)
                val g = ((298 * y - 100 * u - 208 * v + 128) shr 8).coerceIn(0, 255)
                val b = ((298 * y + 516 * u + 128) shr 8).coerceIn(0, 255)
                argb[oy * w + ox] = (0xff shl 24) or (r shl 16) or (g shl 8) or b
            }
        }
        return upright!!.apply { setPixels(argb, 0, w, 0, 0, w, h) }
    }

    private fun whole(buffer: ByteBuffer, into: ByteArray): ByteArray {
        val count = buffer.remaining()
        val array = if (into.size == count) into else ByteArray(count)
        buffer.duplicate().get(array, 0, count)
        return array
    }

    override fun close() {
        segmenter?.close()
        segmenter = null
    }

    private companion object {
        /** Google's selfie segmenter, 16-bit floats: the model MediaPipe's own guide names for people. In the app's assets. */
        const val MODEL = "selfie_segmenter.tflite"
    }
}
