package dev.onlooker.app.check

import android.content.Context
import android.opengl.GLES20
import android.opengl.GLSurfaceView
import dev.onlooker.app.core.VideoFrame
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.FloatBuffer
import java.util.concurrent.atomic.AtomicLong
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

/**
 * Draws decoded frames: the colour half over a chequered ground, through
 * the alpha half, so what is see-through shows as such. The picture keeps
 * its shape and is as large as fits.
 *
 * `show` copies a frame in from any thread. The newest frame is the one
 * drawn; `drawn` counts the frames that reached the screen.
 */
class PictureView(context: Context) : GLSurfaceView(context), GLSurfaceView.Renderer {
    /** Frames that reached the screen. */
    val drawn = AtomicLong()
    /** Frames replaced by a newer one before the screen got to them. */
    val passedOver = AtomicLong()

    /** One frame's bytes, copied out of the decoder. */
    private class Copy(val width: Int, val height: Int) {
        val luma: ByteBuffer = ByteBuffer.allocateDirect(width * height)
        val chroma: ByteBuffer = ByteBuffer.allocateDirect(width * (height / 2))
    }

    // The newest frame waits in `fresh`; copies not in use wait in `spare`.
    // The lock is held only to hand a copy over, never while bytes move.
    private val lock = Any()
    private var fresh: Copy? = null
    private val spare = ArrayList<Copy>()

    private var program = 0
    private val textures = IntArray(2)
    private var textureWidth = 0
    private var textureHeight = 0
    private var viewWidth = 1
    private var viewHeight = 1
    private val corners: FloatBuffer = ByteBuffer.allocateDirect(8 * 4).order(ByteOrder.nativeOrder()).asFloatBuffer()

    init {
        setEGLContextClientVersion(2)
        setRenderer(this)
        renderMode = RENDERMODE_WHEN_DIRTY
    }

    /** Copies the frame in and asks for a draw. The caller still closes the frame. */
    fun show(frame: VideoFrame) {
        var copy = synchronized(lock) { spare.removeLastOrNull() }
        if (copy == null || copy.width != frame.width || copy.height != frame.height)
            copy = Copy(frame.width, frame.height)
        if (!frame.copyTo(copy.luma, copy.chroma)) return
        synchronized(lock) {
            fresh?.let {
                spare.add(it)
                passedOver.incrementAndGet()
            }
            fresh = copy
        }
        requestRender()
    }

    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        program = link(VERTEX, FRAGMENT)
        GLES20.glGenTextures(2, textures, 0)
        for (texture in textures) {
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE)
            GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE)
        }
        textureWidth = 0
        textureHeight = 0
    }

    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
        viewWidth = width
        viewHeight = height
        GLES20.glViewport(0, 0, width, height)
    }

    override fun onDrawFrame(gl: GL10?) {
        val copy = synchronized(lock) { fresh.also { fresh = null } }
        if (copy != null) {
            upload(copy)
            synchronized(lock) { spare.add(copy) }
        }
        val counted = copy != null
        GLES20.glClearColor(0f, 0f, 0f, 1f)
        GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT)
        if (textureWidth == 0) return

        // The picture is the frame's upper half: as wide, half as tall.
        val picture = textureWidth.toFloat() / (textureHeight / 2f)
        val view = viewWidth.toFloat() / viewHeight
        val x = if (picture > view) 1f else picture / view
        val yy = if (picture > view) view / picture else 1f
        corners.clear()
        corners.put(floatArrayOf(-x, -yy, x, -yy, -x, yy, x, yy)).flip()

        GLES20.glUseProgram(program)
        val position = GLES20.glGetAttribLocation(program, "position")
        GLES20.glEnableVertexAttribArray(position)
        GLES20.glVertexAttribPointer(position, 2, GLES20.GL_FLOAT, false, 0, corners)
        GLES20.glUniform2f(GLES20.glGetUniformLocation(program, "half_size"), x, yy)
        GLES20.glUniform2f(
            GLES20.glGetUniformLocation(program, "squares"), viewWidth * x / SQUARE_PIXELS, viewHeight * yy / SQUARE_PIXELS,
        )
        GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, textures[0])
        GLES20.glUniform1i(GLES20.glGetUniformLocation(program, "luma"), 0)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE1)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, textures[1])
        GLES20.glUniform1i(GLES20.glGetUniformLocation(program, "chroma"), 1)
        GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, 4)
        if (counted) drawn.incrementAndGet()
    }

    private fun upload(copy: Copy) {
        val y = copy.luma
        val c = copy.chroma
        val frameWidth = copy.width
        val frameHeight = copy.height
        val sized = textureWidth == frameWidth && textureHeight == frameHeight
        GLES20.glPixelStorei(GLES20.GL_UNPACK_ALIGNMENT, 1)
        y.position(0)
        c.position(0)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, textures[0])
        if (sized) {
            GLES20.glTexSubImage2D(
                GLES20.GL_TEXTURE_2D, 0, 0, 0, frameWidth, frameHeight, GLES20.GL_LUMINANCE, GLES20.GL_UNSIGNED_BYTE, y,
            )
        } else {
            GLES20.glTexImage2D(
                GLES20.GL_TEXTURE_2D, 0, GLES20.GL_LUMINANCE, frameWidth, frameHeight, 0,
                GLES20.GL_LUMINANCE, GLES20.GL_UNSIGNED_BYTE, y,
            )
        }
        // Blue in the brightness, red in the alpha: two bytes a texel.
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, textures[1])
        if (sized) {
            GLES20.glTexSubImage2D(
                GLES20.GL_TEXTURE_2D, 0, 0, 0, frameWidth / 2, frameHeight / 2,
                GLES20.GL_LUMINANCE_ALPHA, GLES20.GL_UNSIGNED_BYTE, c,
            )
        } else {
            GLES20.glTexImage2D(
                GLES20.GL_TEXTURE_2D, 0, GLES20.GL_LUMINANCE_ALPHA, frameWidth / 2, frameHeight / 2, 0,
                GLES20.GL_LUMINANCE_ALPHA, GLES20.GL_UNSIGNED_BYTE, c,
            )
        }
        textureWidth = frameWidth
        textureHeight = frameHeight
    }

    private fun link(vertex: String, fragment: String): Int {
        val program = GLES20.glCreateProgram()
        for ((type, source) in listOf(GLES20.GL_VERTEX_SHADER to vertex, GLES20.GL_FRAGMENT_SHADER to fragment)) {
            val shader = GLES20.glCreateShader(type)
            GLES20.glShaderSource(shader, source)
            GLES20.glCompileShader(shader)
            val ok = IntArray(1)
            GLES20.glGetShaderiv(shader, GLES20.GL_COMPILE_STATUS, ok, 0)
            check(ok[0] != 0) { GLES20.glGetShaderInfoLog(shader) }
            GLES20.glAttachShader(program, shader)
        }
        GLES20.glLinkProgram(program)
        return program
    }

    private companion object {
        /** The side of one square of the ground, in screen pixels. */
        const val SQUARE_PIXELS = 48f

        const val VERTEX = """
            attribute vec2 position;
            uniform vec2 half_size;
            varying vec2 at;
            void main() {
                at = vec2(position.x / half_size.x, -position.y / half_size.y) * 0.5 + 0.5;
                gl_Position = vec4(position, 0.0, 1.0);
            }
        """

        // The frame is BT.709 in video range (16 to 235), as the headset's
        // encoder is told (core/src/video/android/mediacodec_encoder.cpp).
        // Its colour is already multiplied by its alpha.
        const val FRAGMENT = """
            precision mediump float;
            uniform sampler2D luma;
            uniform sampler2D chroma;
            uniform vec2 squares;
            varying vec2 at;
            void main() {
                vec2 colour_at = vec2(at.x, at.y * 0.5);
                vec2 alpha_at = vec2(at.x, at.y * 0.5 + 0.5);
                float y = (texture2D(luma, colour_at).r - 16.0 / 255.0) * (255.0 / 219.0);
                vec2 c = (texture2D(chroma, colour_at).ra - 128.0 / 255.0) * (255.0 / 224.0);
                vec3 colour = vec3(y + 1.5748 * c.y, y - 0.1873 * c.x - 0.4681 * c.y, y + 1.8556 * c.x);
                float alpha = clamp((texture2D(luma, alpha_at).r - 16.0 / 255.0) * (255.0 / 219.0), 0.0, 1.0);
                vec2 square = floor(at * squares);
                float ground = mod(square.x + square.y, 2.0) < 0.5 ? 0.22 : 0.32;
                gl_FragColor = vec4(clamp(colour, 0.0, 1.0) + (1.0 - alpha) * vec3(ground), 1.0);
            }
        """
    }
}
