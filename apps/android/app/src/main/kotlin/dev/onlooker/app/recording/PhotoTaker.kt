package dev.onlooker.app.recording

import android.graphics.Bitmap
import android.opengl.GLES20
import android.os.Handler
import android.os.Looper
import android.util.Log
import java.io.File
import java.io.FileOutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.atomic.AtomicReference
import kotlin.concurrent.thread

/**
 * Takes photos: when asked, the next finished picture is copied upright
 * into a JPEG file.
 *
 * `take` may be called from any thread. The picture's pixels are read on
 * the drawing thread; a thread made for the one photo compresses and
 * writes them. The answer comes on the main thread.
 */
class PhotoTaker : PictureSink {
    private class Request(val file: File, val done: (File?) -> Unit) {
        lateinit var tooLate: Runnable
    }

    private val main = Handler(Looper.getMainLooper())
    private val waiting = AtomicReference<Request?>(null)

    // The drawing thread only: where the picture is drawn upright to be read.
    private var texture = 0
    private var buffer = 0
    private var width = 0
    private var height = 0

    /**
     * Writes the next finished picture into `file` and calls `done` with
     * it, on the main thread. `done` gets null if no picture comes within
     * PICTURE_WAIT_MS, if the photo could not be written, or if `take` is
     * called again first.
     */
    fun take(file: File, done: (File?) -> Unit) {
        val request = Request(file, done)
        request.tooLate = Runnable { if (waiting.compareAndSet(request, null)) done(null) }
        waiting.getAndSet(request)?.let { answer(it, null) }
        main.postDelayed(request.tooLate, PICTURE_WAIT_MS)
    }

    override fun picture(texture: Int, width: Int, height: Int, upright: FloatArray, turned: Boolean, time: Double) {
        val request = waiting.getAndSet(null) ?: return
        val pixels: ByteBuffer
        val w = if (turned) height else width
        val h = if (turned) width else height
        try {
            pixels = read(texture, w, h, upright)
        } catch (e: Exception) {
            Log.w(TAG, "the picture could not be read", e)
            answer(request, null)
            return
        }
        thread(name = "photo") {
            val written = try {
                val bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
                bitmap.copyPixelsFromBuffer(pixels)
                request.file.parentFile?.mkdirs()
                val whole = FileOutputStream(request.file).use { bitmap.compress(Bitmap.CompressFormat.JPEG, JPEG_QUALITY, it) }
                bitmap.recycle()
                whole
            } catch (e: Exception) {
                Log.w(TAG, "the photo could not be written", e)
                false
            }
            if (!written) request.file.delete()
            answer(request, if (written) request.file else null)
        }
    }

    override fun contextLost() {
        texture = 0
        buffer = 0
        width = 0
        height = 0
        UprightDrawing.forget()
    }

    private fun answer(request: Request, file: File?) {
        main.removeCallbacks(request.tooLate)
        main.post { request.done(file) }
    }

    /**
     * Draws the picture upright, `w` by `h`, and gives its pixels: four
     * bytes each, red first, the top row first, which is what a bitmap
     * takes.
     */
    private fun read(picture: Int, w: Int, h: Int, upright: FloatArray): ByteBuffer {
        size(w, h)
        val pixels = ByteBuffer.allocateDirect(w * h * BYTES_A_PIXEL).order(ByteOrder.nativeOrder())
        GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, buffer)
        try {
            GLES20.glViewport(0, 0, w, h)
            UprightDrawing.draw(picture, upright, fromTop = true)
            GLES20.glPixelStorei(GLES20.GL_PACK_ALIGNMENT, 1)
            GLES20.glReadPixels(0, 0, w, h, GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, pixels)
            val error = GLES20.glGetError()
            check(error == GLES20.GL_NO_ERROR) { "glReadPixels: $error" }
        } finally {
            GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
        }
        pixels.position(0)
        return pixels
    }

    private fun size(w: Int, h: Int) {
        if (buffer != 0 && w == width && h == height) return
        if (buffer != 0) {
            GLES20.glDeleteFramebuffers(1, intArrayOf(buffer), 0)
            GLES20.glDeleteTextures(1, intArrayOf(texture), 0)
        }
        val names = IntArray(2)
        GLES20.glGenTextures(1, names, 0)
        GLES20.glGenFramebuffers(1, names, 1)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, names[0])
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR)
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR)
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE)
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE)
        GLES20.glTexImage2D(
            GLES20.GL_TEXTURE_2D, 0, GLES20.GL_RGBA, w, h, 0, GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, null,
        )
        GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, names[1])
        GLES20.glFramebufferTexture2D(
            GLES20.GL_FRAMEBUFFER, GLES20.GL_COLOR_ATTACHMENT0, GLES20.GL_TEXTURE_2D, names[0], 0,
        )
        val status = GLES20.glCheckFramebufferStatus(GLES20.GL_FRAMEBUFFER)
        GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
        texture = names[0]
        buffer = names[1]
        width = w
        height = h
        check(status == GLES20.GL_FRAMEBUFFER_COMPLETE) { "framebuffer: $status" }
    }

    private companion object {
        const val TAG = "PhotoTaker"

        /** The JPEG's quality, of 100. The iPhone app writes HEIC at 0.9. */
        const val JPEG_QUALITY = 90

        /** A request that gets no picture within this gives nothing, milliseconds. The iPhone app's rule. */
        const val PICTURE_WAIT_MS = 1000L

        /** Red, green, blue and alpha, a byte each. */
        const val BYTES_A_PIXEL = 4
    }
}
