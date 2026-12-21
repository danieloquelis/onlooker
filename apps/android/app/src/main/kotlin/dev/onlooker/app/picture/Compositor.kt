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
 * - `mask` gives a kept image its people mask (PeopleMask). With
 *   `peopleOn`, `compose` lets the camera show where the mask says person
 *   and the picture's content is farther than the person, by the core's
 *   rule of depth (PROTOCOL.md, "Distances"). The person's distance is the
 *   one the headset sent with the picture (Picture.wearerMetres), or
 *   `peopleMetres`.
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
        /** The people mask's texture, 0 until one is made, and whether it is this image's. */
        internal var mask = 0
        internal var masked = false
    }

    /** People are shown in front of content that is farther than they are (PeopleInFront). */
    var peopleOn = false

    /**
     * How far people are taken to stand from the lens, metres, in pictures
     * the headset sends no distance of the wearer's with. 0: such pictures
     * are composed without the mask.
     */
    var peopleMetres = 0f

    /**
     * While `peopleOn`: pictures composed with a people mask, and without
     * one. Without: the person's distance was not known, the frame carried
     * no distances, or no mask was made near the picture's key image.
     */
    var withPeople = 0L
        private set
    var withoutPeople = 0L
        private set

    // The core's rule of depth: range, zero level, far level, far slack, margin, ramp.
    private val rule: FloatArray by lazy { OnlookerCore.depthRule() }
    private val imageCorners = floats(FloatArray(8))
    // From the camera texture's coordinates to the camera image's, column by column.
    private val toImage = floatArrayOf(1f, 0f, 0f, 0f, 1f, 0f, 0f, 0f, 1f)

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
            if (peopleOn) {
                whole.position(0)
                imageCorners.position(0)
                frame.transformCoordinates2d(
                    Coordinates2d.OPENGL_NORMALIZED_DEVICE_COORDINATES, whole, Coordinates2d.IMAGE_NORMALIZED, imageCorners,
                )
                textureToImage()
            }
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
        image.masked = false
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

    /**
     * Works out `toImage` from the screen's corners, which `frame` has just
     * given in both coordinates: the camera texture's (`screenAt`) and the
     * camera image's (`imageCorners`). The people mask is made from the
     * camera image, which is not the same part of the sensor as the
     * texture, so a place in one is not the same place in the other. Both
     * are 0 to 1 across and down, and the way between them is straight:
     *
     *     image = i + [c d] [a b]^-1 (texture - t)
     *
     * with t and i the first corner in each, a and b the texture's steps to
     * the second and third corners, c and d the image's.
     */
    private fun textureToImage() {
        val tx = screenAt.get(0)
        val ty = screenAt.get(1)
        val ax = screenAt.get(2) - tx
        val ay = screenAt.get(3) - ty
        val bx = screenAt.get(4) - tx
        val by = screenAt.get(5) - ty
        val ix = imageCorners.get(0)
        val iy = imageCorners.get(1)
        val cx = imageCorners.get(2) - ix
        val cy = imageCorners.get(3) - iy
        val dx = imageCorners.get(4) - ix
        val dy = imageCorners.get(5) - iy
        val det = ax * by - bx * ay
        // The corners in a line: the last matrix stays.
        if (abs(det) < 1e-9f) return
        val m00 = (cx * by - dx * ay) / det
        val m01 = (dx * ax - cx * bx) / det
        val m10 = (cy * by - dy * ay) / det
        val m11 = (dy * ax - cy * bx) / det
        toImage[0] = m00
        toImage[1] = m10
        toImage[2] = 0f
        toImage[3] = m01
        toImage[4] = m11
        toImage[5] = 0f
        toImage[6] = ix - m00 * tx - m01 * ty
        toImage[7] = iy - m10 * tx - m11 * ty
        toImage[8] = 1f
    }

    /**
     * Gives the key image taken at `time` its people mask, if that image
     * is still kept: a mask can take longer than twelve key images.
     */
    fun mask(time: Double, mask: PersonSegmenter.Mask) {
        val image = kept.firstOrNull { it.time == time } ?: return
        if (image.mask == 0) {
            val names = IntArray(1)
            GLES20.glGenTextures(1, names, 0)
            image.mask = names[0]
            plain(image.mask)
        }
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, image.mask)
        // The mask's rows are as long as it is wide, whatever its width.
        GLES20.glPixelStorei(GLES20.GL_UNPACK_ALIGNMENT, 1)
        mask.bytes.position(0)
        GLES20.glTexImage2D(
            GLES20.GL_TEXTURE_2D, 0, GLES20.GL_LUMINANCE, mask.width, mask.height, 0,
            GLES20.GL_LUMINANCE, GLES20.GL_UNSIGNED_BYTE, mask.bytes,
        )
        image.masked = true
    }

    /**
     * The people mask for a kept image: its own, or the one of the image
     * taken nearest to it, no more than PEOPLE_MASK_HELD key images away.
     */
    private fun peopleFor(image: Kept): Kept? {
        if (image.masked) return image
        val times = kept.map { it.time }.filter { !it.isNaN() }.sorted()
        val held = usualStep(times) * (PEOPLE_MASK_HELD + 0.5)
        return kept.filter { it.masked && !it.time.isNaN() && abs(it.time - image.time) <= held }
            .minByOrNull { abs(it.time - image.time) }
    }

    /** Forgets the key images and the turns: the tracker has started again. */
    fun forget() {
        for (image in kept) {
            image.time = Double.NaN
            image.masked = false
        }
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
        // The headset's word for the wearer's distance where it gives one, else the set one.
        val personMetres = if (picture.wearerMetres > 0f) picture.wearerMetres else peopleMetres
        val people = if (peopleOn && personMetres > 0f && picture.distances) peopleFor(match.image) else null
        if (peopleOn) {
            if (people != null) withPeople++ else withoutPeople++
        }
        GLES20.glUniform1f(GLES20.glGetUniformLocation(composeProgram, "people"), if (people != null) 1f else 0f)
        if (people != null) {
            GLES20.glActiveTexture(GLES20.GL_TEXTURE3)
            GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, people.mask)
            GLES20.glUniform1i(GLES20.glGetUniformLocation(composeProgram, "mask"), 3)
            GLES20.glUniformMatrix3fv(GLES20.glGetUniformLocation(composeProgram, "to_image"), 1, false, toImage, 0)
            GLES20.glUniform1f(GLES20.glGetUniformLocation(composeProgram, "person_metres"), personMetres)
            // The rule's numbers: metres a level, the level at 0 m, the last level that is a distance, margin, ramp.
            val (range, zero, far, slack) = rule
            GLES20.glUniform1f(GLES20.glGetUniformLocation(composeProgram, "metres_a_level"), range / (far - zero))
            GLES20.glUniform1f(GLES20.glGetUniformLocation(composeProgram, "zero_level"), zero)
            GLES20.glUniform1f(GLES20.glGetUniformLocation(composeProgram, "last_level"), far - slack)
            GLES20.glUniform1f(GLES20.glGetUniformLocation(composeProgram, "margin"), rule[4])
            GLES20.glUniform1f(GLES20.glGetUniformLocation(composeProgram, "ramp"), rule[5])
            // One distance stands for two by two pixels: each is read whole, not blended with its neighbour.
            GLES20.glUniform2f(GLES20.glGetUniformLocation(composeProgram, "distances"), pictureWidth / 2f, pictureHeight / 2f)
        }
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
            val masks = old.map { it.mask }.filter { it != 0 }.toIntArray()
            if (masks.isNotEmpty()) GLES20.glDeleteTextures(masks.size, masks, 0)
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

        /**
         * A key image with no people mask of its own takes the mask of the
         * nearest one that has, this many key images away at most. At 30 a
         * second a swinging hand moves about 3 cm in one, so a far mask
         * sits a little off; but a person shown with a mask a fifth of a
         * second old is seen less than one who drops behind the content
         * for a picture and comes back. Chosen: with a reach of 1, about
         * one picture in ten found no mask on a Galaxy S24, and they came
         * singly.
         */
        const val PEOPLE_MASK_HELD = 6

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
            uniform float people;
            uniform sampler2D mask;
            uniform mat3 to_image;
            uniform float person_metres;
            uniform float metres_a_level;
            uniform float zero_level;
            uniform float last_level;
            uniform float margin;
            uniform float ramp;
            uniform vec2 distances;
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
                float real = 0.0;
                // Where the moved picture does not cover the image there is
                // no content, and the camera shows.
                if (p.z > 0.0 && q.x >= 0.0 && q.x <= 1.0 && q.y >= 0.0 && q.y <= 1.0) {
                    vec2 colour_at = vec2(q.x, clamp(q.y * 0.5, edge, 0.5 - edge));
                    vec2 alpha_at = vec2(q.x, clamp(q.y * 0.5 + 0.5, 0.5 + edge, 1.0 - edge));
                    float y = (texture2D(luma, colour_at).r - 16.0 / 255.0) * (255.0 / 219.0);
                    vec2 c = (texture2D(chroma, colour_at).ra - 128.0 / 255.0) * (255.0 / 224.0);
                    colour = clamp(vec3(y + 1.5748 * c.y, y - 0.1873 * c.x - 0.4681 * c.y, y + 1.8556 * c.x), 0.0, 1.0);
                    alpha = clamp((texture2D(luma, alpha_at).r - 16.0 / 255.0) * (255.0 / 219.0), 0.0, 1.0);
                    if (people > 0.5) {
                        // How much of the camera shows in place of the
                        // content, 0 to 1: the core's rule
                        // (onlooker_real_in_front), the real thing being a
                        // person at person_metres. 0 where the content has no
                        // distance, else 0 until the person is nearer by the
                        // margin, then up to 1 over the ramp.

                        // The content's distance here, as a level. One level
                        // stands for two by two pixels, so a place at the rim
                        // of content can have alpha and yet read as far, and
                        // the content would show as a line around the person:
                        // the nearest of the place and its neighbours is
                        // taken. Each is read at its middle, not blended.
                        vec2 level_at = (floor(alpha_at * distances) + 0.5) / distances;
                        float level = 255.0;
                        for (int dy = -1; dy <= 1; dy++) {
                            for (int dx = -1; dx <= 1; dx++) {
                                vec2 near_at = level_at + vec2(float(dx), float(dy)) / distances;
                                // Not over the middle of the frame into the colour half.
                                near_at.y = max(near_at.y, 0.5 + 0.5 / distances.y);
                                level = min(level, texture2D(chroma, near_at).r * 255.0);
                            }
                        }
                        // The person here. The mask is of the camera image
                        // made upright, a quarter turn clockwise: its x runs
                        // against the image's y, its y along the image's x.
                        // From unsure to sure over the middle fifth of the
                        // model's sureness: chosen, for an edge that is
                        // neither hard nor wide.
                        vec2 image_at = (to_image * vec3(at, 1.0)).xy;
                        float person = smoothstep(0.4, 0.6, texture2D(mask, vec2(1.0 - image_at.y, image_at.x)).r);
                        float content = (level - zero_level) * metres_a_level;
                        float nearer = clamp((content - person_metres - margin) / ramp, 0.0, 1.0);
                        real = person * nearer * step(level, last_level);
                    }
                }
                vec3 mixed = to_linear(colour) + to_linear(behind) * (1.0 - alpha);
                gl_FragColor = vec4(from_linear(mix(mixed, to_linear(behind), real)), 1.0);
            }
        """
    }
}
