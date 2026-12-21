package dev.onlooker.app.picture

import android.opengl.GLES11Ext
import android.opengl.GLES20
import com.google.ar.core.Coordinates2d
import com.google.ar.core.Frame
import dev.onlooker.app.core.OnlookerCore
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.FloatBuffer
import kotlin.math.abs
import kotlin.math.acos
import kotlin.math.min

/**
 * Puts the headset's pictures over the camera's images (docs/DESIGN.md,
 * "How one frame travels"). Made and used on the drawing thread.
 *
 * - `keep` copies a key frame's camera image, scaled to the picture's size.
 *   The last KEY_IMAGES_KEPT are kept, each with its time and how the
 *   camera was turned.
 * - `match` finds the kept image taken nearest a picture's moment.
 * - `compose` draws `colour + camera * (1 - alpha)` in linear light into
 *   the result, the picture moved first by as much as the phone turned
 *   since the pose it was drawn from.
 * - `showResult` and `showCamera` draw to the screen.
 *
 * Everything here is in the camera texture's own coordinates, 0 to 1
 * across and down the camera image, so the screen's rotation only matters
 * when drawing to the screen.
 */
class Compositor {
    /** The camera's texture, for the tracker to fill. */
    val cameraTexture: Int

    /** What `match` found for a picture's moment. */
    sealed class Match {
        class Found(internal val image: Kept) : Match() {
            /** The camera image's time, phone clock, seconds. */
            val time: Double get() = image.time
        }
        /** The moment is later than the newest image kept. */
        object Wait : Match()
        /** Too old to be kept still, or its key frame was never kept. */
        object None : Match()
    }

    class Kept internal constructor(internal val texture: Int, internal val buffer: Int) {
        internal var time = Double.NaN
        internal val rotation = FloatArray(4)
    }

    private var width = 0
    private var height = 0
    private var kept = emptyList<Kept>()
    private var newest = -1
    private var result: Kept? = null

    // How the camera was turned at each of its last frames.
    private val poseTimes = DoubleArray(POSES_KEPT) { Double.NaN }
    private val poseRotations = Array(POSES_KEPT) { FloatArray(4) }
    private var poseNext = 0

    private val pictureTextures = IntArray(2)
    private var pictureWidth = 0
    private var pictureHeight = 0

    private val copyProgram: Int
    private val showProgram: Int
    private val composeProgram: Int
    private val whole = floats(floatArrayOf(-1f, -1f, 1f, -1f, -1f, 1f, 1f, 1f))
    private val wholeAt = floats(floatArrayOf(0f, 0f, 1f, 0f, 0f, 1f, 1f, 1f))
    private val screenAt = floats(FloatArray(8))
    private val matrix = FloatArray(9)
    private var placed = false

    /** The result's texture and size; 0 until the first key image is kept. */
    val resultTexture: Int get() = result?.texture ?: 0
    val resultWidth: Int get() = width
    val resultHeight: Int get() = height

    /**
     * Texture coordinates that show the result upright, for the corners
     * bottom left, bottom right, top left, top right; and whether upright
     * swaps width and height. The screen's own, without its cropping.
     */
    val upright = FloatArray(8)
    var turned = false
        private set

    /** The turn undone in the last picture composed, degrees. */
    var lastTurn = 0.0
        private set

    init {
        val names = IntArray(1)
        GLES20.glGenTextures(1, names, 0)
        cameraTexture = names[0]
        GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, cameraTexture)
        GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR)
        GLES20.glTexParameteri(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR)
        GLES20.glGenTextures(2, pictureTextures, 0)
        for (texture in pictureTextures) plain(texture)
        copyProgram = program(VERTEX, CAMERA_FRAGMENT)
        showProgram = program(VERTEX, SHOW_FRAGMENT)
        composeProgram = program(VERTEX, COMPOSE_FRAGMENT)
    }

    /** Call for each camera frame, before anything is drawn to the screen. */
    fun frame(frame: Frame) {
        // A compositor made anew for a session that is already running is
        // not told of a change: it asks once by itself.
        if (!placed || frame.hasDisplayGeometryChanged()) {
            placed = true
            whole.position(0)
            screenAt.position(0)
            frame.transformCoordinates2d(
                Coordinates2d.OPENGL_NORMALIZED_DEVICE_COORDINATES, whole, Coordinates2d.TEXTURE_NORMALIZED, screenAt,
            )
            // The screen shows a part of the image; each corner pushed out
            // to the image's own corner shows all of it.
            for (i in 0 until 8) upright[i] = if (screenAt.get(i) < 0.5f) 0f else 1f
            // Along the bottom edge the image's second coordinate changes
            // when the image lies on its side.
            turned = upright[0] == upright[2]
        }
    }

    /** Remembers how the camera was turned at the frame taken at `time`. */
    fun remember(time: Double, rotation: FloatArray) {
        poseTimes[poseNext] = time
        rotation.copyInto(poseRotations[poseNext])
        poseNext = (poseNext + 1) % POSES_KEPT
    }

    /**
     * Keeps the camera's image as it is now, as the key image taken at
     * `time`, `pictureWidth` across and as tall as the camera image's shape
     * makes it (`intr`: fx, fy, cx, cy, width, height).
     */
    fun keep(time: Double, rotation: FloatArray, intr: FloatArray, pictureWidth: Int) {
        size(pictureWidth, Math.round(pictureWidth * intr[5] / intr[4] / 2) * 2)
        newest = (newest + 1) % kept.size
        val image = kept[newest]
        image.time = time
        rotation.copyInto(image.rotation)
        GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, image.buffer)
        GLES20.glViewport(0, 0, width, height)
        GLES20.glUseProgram(copyProgram)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
        GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, cameraTexture)
        GLES20.glUniform1i(GLES20.glGetUniformLocation(copyProgram, "camera"), 0)
        quad(copyProgram, wholeAt)
        GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
    }

    /**
     * The image for a picture that stands for `time`: the one taken
     * nearest, if it is within half the time between two key images. That
     * time is read from the images kept, so a key frame that was skipped
     * leaves a gap no picture is matched into.
     */
    fun match(time: Double): Match {
        val times = kept.map { it.time }.filter { !it.isNaN() }.sorted()
        if (times.isEmpty()) return Match.Wait
        val reach = usualStep(times) / 2
        val nearest = kept.filter { !it.time.isNaN() }.minBy { abs(it.time - time) }
        if (abs(nearest.time - time) <= reach) return Match.Found(nearest)
        return if (time > times.last()) Match.Wait else Match.None
    }

    /** Forgets the key images and the turns: the tracker has started again. */
    fun forget() {
        for (image in kept) image.time = Double.NaN
        poseTimes.fill(Double.NaN)
    }

    /** Draws the picture over its camera image, into the result. */
    fun compose(picture: Picture, match: Match.Found, intr: FloatArray) {
        val into = result ?: return
        upload(picture)
        correction(picture.poseTime, match.image.rotation, intr)

        GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, into.buffer)
        GLES20.glViewport(0, 0, width, height)
        GLES20.glUseProgram(composeProgram)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, match.image.texture)
        GLES20.glUniform1i(GLES20.glGetUniformLocation(composeProgram, "camera"), 0)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE1)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, pictureTextures[0])
        GLES20.glUniform1i(GLES20.glGetUniformLocation(composeProgram, "luma"), 1)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE2)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, pictureTextures[1])
        GLES20.glUniform1i(GLES20.glGetUniformLocation(composeProgram, "chroma"), 2)
        GLES20.glUniformMatrix3fv(GLES20.glGetUniformLocation(composeProgram, "to_picture"), 1, false, matrix, 0)
        // Keeps a sample of one half a whole row away from the other half.
        GLES20.glUniform1f(GLES20.glGetUniformLocation(composeProgram, "edge"), 1f / pictureHeight)
        quad(composeProgram, wholeAt)
        GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
    }

    /** Copies a kept camera image into the result as it is: no headset picture comes. */
    fun plain(match: Match.Found) {
        val into = result ?: return
        GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, into.buffer)
        GLES20.glViewport(0, 0, width, height)
        GLES20.glUseProgram(showProgram)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, match.image.texture)
        GLES20.glUniform1i(GLES20.glGetUniformLocation(showProgram, "camera"), 0)
        quad(showProgram, wholeAt)
        GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
    }

    /** The key image kept last, and its time; null if none. */
    fun newestImage(): Match.Found? = kept.getOrNull(newest)?.takeIf { !it.time.isNaN() }?.let { Match.Found(it) }

    /** Draws the last composed picture to the screen. */
    fun showResult(viewWidth: Int, viewHeight: Int) {
        val from = result ?: return
        GLES20.glViewport(0, 0, viewWidth, viewHeight)
        GLES20.glUseProgram(showProgram)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, from.texture)
        GLES20.glUniform1i(GLES20.glGetUniformLocation(showProgram, "camera"), 0)
        quad(showProgram, screenAt)
    }

    /** Draws the camera's image to the screen, as it is now. */
    fun showCamera(viewWidth: Int, viewHeight: Int) {
        GLES20.glViewport(0, 0, viewWidth, viewHeight)
        GLES20.glUseProgram(copyProgram)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
        GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, cameraTexture)
        GLES20.glUniform1i(GLES20.glGetUniformLocation(copyProgram, "camera"), 0)
        quad(copyProgram, screenAt)
    }

    /**
     * Sets `matrix`: from a place in the camera image to the place in the
     * picture that belongs there, both 0 to 1 across and down. The core
     * gives the way from the picture to the image, in the image's pixels.
     */
    private fun correction(poseTime: Double, image: FloatArray, intr: FloatArray) {
        identity()
        lastTurn = 0.0
        if (poseTime == 0.0) return
        val drawn = (0 until POSES_KEPT).firstOrNull { abs(poseTimes[it] - poseTime) <= POSE_MATCH } ?: return
        val from = poseRotations[drawn]
        val dot = abs(from[0] * image[0] + from[1] * image[1] + from[2] * image[2] + from[3] * image[3])
        val turn = Math.toDegrees(2 * acos(min(1.0, dot.toDouble())))
        if (turn < TURN_WORTH_UNDOING) return
        val m = OnlookerCore.pictureCorrection(intr, from, image) ?: return
        // In pixels, row by row: a b c / d e f / g h i. The same with both
        // images' sides taken as 1: S^-1 M S, S scaling by width and height.
        val w = intr[4]
        val h = intr[5]
        val a = m[0]; val b = m[1] * h / w; val c = m[2] / w
        val d = m[3] * w / h; val e = m[4]; val f = m[5] / h
        val g = m[6] * w; val hh = m[7] * h; val i = m[8]
        // Its inverse, for the shader, which asks where a place in the
        // image comes from.
        val det = a * (e * i - f * hh) - b * (d * i - f * g) + c * (d * hh - e * g)
        if (abs(det) < 1e-12f) return
        val inverse = floatArrayOf(
            (e * i - f * hh) / det, (c * hh - b * i) / det, (b * f - c * e) / det,
            (f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det,
            (d * hh - e * g) / det, (b * g - a * hh) / det, (a * e - b * d) / det,
        )
        // OpenGL takes a matrix column by column.
        for (row in 0 until 3) for (column in 0 until 3) matrix[column * 3 + row] = inverse[row * 3 + column]
        lastTurn = turn
    }

    private fun identity() {
        matrix.fill(0f)
        matrix[0] = 1f
        matrix[4] = 1f
        matrix[8] = 1f
    }

    private fun upload(picture: Picture) {
        val sized = pictureWidth == picture.width && pictureHeight == picture.height
        GLES20.glPixelStorei(GLES20.GL_UNPACK_ALIGNMENT, 1)
        picture.luma.position(0)
        picture.chroma.position(0)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE1)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, pictureTextures[0])
        if (sized) GLES20.glTexSubImage2D(
            GLES20.GL_TEXTURE_2D, 0, 0, 0, picture.width, picture.height,
            GLES20.GL_LUMINANCE, GLES20.GL_UNSIGNED_BYTE, picture.luma,
        ) else GLES20.glTexImage2D(
            GLES20.GL_TEXTURE_2D, 0, GLES20.GL_LUMINANCE, picture.width, picture.height, 0,
            GLES20.GL_LUMINANCE, GLES20.GL_UNSIGNED_BYTE, picture.luma,
        )
        // Blue in the brightness, red in the alpha: two bytes a texel.
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, pictureTextures[1])
        if (sized) GLES20.glTexSubImage2D(
            GLES20.GL_TEXTURE_2D, 0, 0, 0, picture.width / 2, picture.height / 2,
            GLES20.GL_LUMINANCE_ALPHA, GLES20.GL_UNSIGNED_BYTE, picture.chroma,
        ) else GLES20.glTexImage2D(
            GLES20.GL_TEXTURE_2D, 0, GLES20.GL_LUMINANCE_ALPHA, picture.width / 2, picture.height / 2, 0,
            GLES20.GL_LUMINANCE_ALPHA, GLES20.GL_UNSIGNED_BYTE, picture.chroma,
        )
        pictureWidth = picture.width
        pictureHeight = picture.height
    }

    private fun size(newWidth: Int, newHeight: Int) {
        if (newWidth == width && newHeight == height) return
        val old = kept + listOfNotNull(result)
        if (old.isNotEmpty()) {
            GLES20.glDeleteFramebuffers(old.size, old.map { it.buffer }.toIntArray(), 0)
            GLES20.glDeleteTextures(old.size, old.map { it.texture }.toIntArray(), 0)
        }
        width = newWidth
        height = newHeight
        kept = List(KEY_IMAGES_KEPT) { target() }
        result = target()
        newest = -1
    }

    private fun target(): Kept {
        val names = IntArray(2)
        GLES20.glGenTextures(1, names, 0)
        GLES20.glGenFramebuffers(1, names, 1)
        plain(names[0])
        GLES20.glTexImage2D(
            GLES20.GL_TEXTURE_2D, 0, GLES20.GL_RGBA, width, height, 0, GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, null,
        )
        GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, names[1])
        GLES20.glFramebufferTexture2D(
            GLES20.GL_FRAMEBUFFER, GLES20.GL_COLOR_ATTACHMENT0, GLES20.GL_TEXTURE_2D, names[0], 0,
        )
        GLES20.glBindFramebuffer(GLES20.GL_FRAMEBUFFER, 0)
        return Kept(names[0], names[1])
    }

    private fun plain(texture: Int) {
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MIN_FILTER, GLES20.GL_LINEAR)
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_MAG_FILTER, GLES20.GL_LINEAR)
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_S, GLES20.GL_CLAMP_TO_EDGE)
        GLES20.glTexParameteri(GLES20.GL_TEXTURE_2D, GLES20.GL_TEXTURE_WRAP_T, GLES20.GL_CLAMP_TO_EDGE)
    }

    private fun quad(program: Int, at: FloatBuffer) {
        GLES20.glDisable(GLES20.GL_DEPTH_TEST)
        GLES20.glDisable(GLES20.GL_BLEND)
        val corner = GLES20.glGetAttribLocation(program, "corner")
        val where = GLES20.glGetAttribLocation(program, "where")
        whole.position(0)
        at.position(0)
        GLES20.glVertexAttribPointer(corner, 2, GLES20.GL_FLOAT, false, 0, whole)
        GLES20.glVertexAttribPointer(where, 2, GLES20.GL_FLOAT, false, 0, at)
        GLES20.glEnableVertexAttribArray(corner)
        GLES20.glEnableVertexAttribArray(where)
        GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, 4)
        GLES20.glDisableVertexAttribArray(corner)
        GLES20.glDisableVertexAttribArray(where)
    }

    private fun program(vertex: String, fragment: String): Int {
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

    private fun floats(values: FloatArray): FloatBuffer =
        ByteBuffer.allocateDirect(values.size * 4).order(ByteOrder.nativeOrder()).asFloatBuffer().apply {
            put(values)
            position(0)
        }

    companion object {
        /**
         * How many key images are kept: 0.4 s at 30 a second. A picture has
         * to find its image still here when it arrives. Chosen from what
         * the check found on a Galaxy S24 (README.md, "The picture").
         */
        const val KEY_IMAGES_KEPT = 12

        /** The camera's rotation is kept for this many frames: 2 s at 60 a second, 4 s at 30. */
        const val POSES_KEPT = 120

        /**
         * A picture's pose is the kept one whose time is within this,
         * seconds. The header carries the time to a tenth of a millisecond
         * (PROTOCOL.md, "Packet").
         */
        const val POSE_MATCH = 0.001

        /**
         * A turn smaller than this, degrees, is left alone: a tenth of a
         * pixel in a picture 1440 wide. The iPhone app's number.
         */
        const val TURN_WORTH_UNDOING = 0.005

        /** The time from one key image to the next, until three are kept to read it from. */
        const val KEY_IMAGE_SPACING = 1.0 / 30

        /** The middle one of the steps between neighbours. */
        private fun usualStep(times: List<Double>): Double {
            if (times.size < 3) return KEY_IMAGE_SPACING
            val steps = times.zipWithNext { a, b -> b - a }.sorted()
            val step = steps[steps.size / 2]
            return if (step > 0) step else KEY_IMAGE_SPACING
        }

        private const val VERTEX = """
            attribute vec2 corner;
            attribute vec2 where;
            varying vec2 at;
            void main() {
                gl_Position = vec4(corner, 0.0, 1.0);
                at = where;
            }
        """

        private const val CAMERA_FRAGMENT = """#extension GL_OES_EGL_image_external : require
            precision mediump float;
            uniform samplerExternalOES camera;
            varying vec2 at;
            void main() { gl_FragColor = texture2D(camera, at); }
        """

        private const val SHOW_FRAGMENT = """
            precision mediump float;
            uniform sampler2D camera;
            varying vec2 at;
            void main() { gl_FragColor = texture2D(camera, at); }
        """

        // The picture is BT.709 in video range (16 to 235), as the
        // headset's encoder is told. Its colour is already multiplied by
        // its alpha and written with the sRGB curve; alpha is a plain
        // number, the lower half's brightness alone. Video can go a little
        // past black and white, so both are clamped.
        private const val COMPOSE_FRAGMENT = """
            precision highp float;
            uniform sampler2D camera;
            uniform sampler2D luma;
            uniform sampler2D chroma;
            uniform mat3 to_picture;
            uniform float edge;
            varying vec2 at;
            vec3 to_linear(vec3 c) {
                return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
            }
            vec3 from_linear(vec3 c) {
                return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
            }
            void main() {
                vec3 behind = texture2D(camera, at).rgb;
                vec3 p = to_picture * vec3(at, 1.0);
                vec2 q = p.xy / p.z;
                vec3 colour = vec3(0.0);
                float alpha = 0.0;
                // Where the moved picture does not cover the image there is
                // no content, and the camera shows.
                if (p.z > 0.0 && q.x >= 0.0 && q.x <= 1.0 && q.y >= 0.0 && q.y <= 1.0) {
                    vec2 colour_at = vec2(q.x, clamp(q.y * 0.5, edge, 0.5 - edge));
                    vec2 alpha_at = vec2(q.x, clamp(q.y * 0.5 + 0.5, 0.5 + edge, 1.0 - edge));
                    float y = (texture2D(luma, colour_at).r - 16.0 / 255.0) * (255.0 / 219.0);
                    vec2 c = (texture2D(chroma, colour_at).ra - 128.0 / 255.0) * (255.0 / 224.0);
                    colour = clamp(vec3(y + 1.5748 * c.y, y - 0.1873 * c.x - 0.4681 * c.y, y + 1.8556 * c.x), 0.0, 1.0);
                    alpha = clamp((texture2D(luma, alpha_at).r - 16.0 / 255.0) * (255.0 / 219.0), 0.0, 1.0);
                }
                gl_FragColor = vec4(from_linear(to_linear(colour) + to_linear(behind) * (1.0 - alpha)), 1.0);
            }
        """
    }
}
