package dev.onlooker.app.recording

import android.opengl.EGL14
import android.opengl.EGLContext
import android.opengl.GLES20
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.FloatBuffer

/**
 * Draws a finished picture upright over the whole viewport of whatever is
 * bound to draw into. Used on the drawing thread only. Its program belongs
 * to one OpenGL context and is made again when another one is current.
 */
internal object UprightDrawing {
    private var program = 0
    private var madeIn: EGLContext? = null

    // Bottom left, bottom right, top left, top right: the order of `upright`.
    private val bottomFirst = floats(floatArrayOf(-1f, -1f, 1f, -1f, -1f, 1f, 1f, 1f))
    private val topFirst = floats(floatArrayOf(-1f, 1f, 1f, 1f, -1f, -1f, 1f, -1f))
    private val at = floats(FloatArray(8))

    /**
     * Draws `texture` with `upright` as its coordinates (PictureSink). With
     * `fromTop` the picture's top row is the lowest one drawn, which is the
     * first row glReadPixels gives.
     */
    fun draw(texture: Int, upright: FloatArray, fromTop: Boolean) {
        val context = EGL14.eglGetCurrentContext()
        if (program == 0 || context != madeIn) {
            program = program()
            madeIn = context
        }
        val corners = if (fromTop) topFirst else bottomFirst
        corners.position(0)
        at.position(0)
        at.put(upright, 0, 8)
        at.position(0)
        GLES20.glDisable(GLES20.GL_DEPTH_TEST)
        GLES20.glDisable(GLES20.GL_BLEND)
        GLES20.glUseProgram(program)
        GLES20.glActiveTexture(GLES20.GL_TEXTURE0)
        GLES20.glBindTexture(GLES20.GL_TEXTURE_2D, texture)
        GLES20.glUniform1i(GLES20.glGetUniformLocation(program, "picture"), 0)
        val corner = GLES20.glGetAttribLocation(program, "corner")
        val where = GLES20.glGetAttribLocation(program, "where")
        GLES20.glVertexAttribPointer(corner, 2, GLES20.GL_FLOAT, false, 0, corners)
        GLES20.glVertexAttribPointer(where, 2, GLES20.GL_FLOAT, false, 0, at)
        GLES20.glEnableVertexAttribArray(corner)
        GLES20.glEnableVertexAttribArray(where)
        GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, 4)
        GLES20.glDisableVertexAttribArray(corner)
        GLES20.glDisableVertexAttribArray(where)
    }

    /** The context has gone, and the program with it. */
    fun forget() {
        program = 0
        madeIn = null
    }

    private fun program(): Int {
        val program = GLES20.glCreateProgram()
        for ((type, source) in listOf(GLES20.GL_VERTEX_SHADER to VERTEX, GLES20.GL_FRAGMENT_SHADER to FRAGMENT)) {
            val shader = GLES20.glCreateShader(type)
            GLES20.glShaderSource(shader, source)
            GLES20.glCompileShader(shader)
            val ok = IntArray(1)
            GLES20.glGetShaderiv(shader, GLES20.GL_COMPILE_STATUS, ok, 0)
            check(ok[0] != 0) { GLES20.glGetShaderInfoLog(shader) }
            GLES20.glAttachShader(program, shader)
            // The program keeps the shader until it is deleted itself.
            GLES20.glDeleteShader(shader)
        }
        GLES20.glLinkProgram(program)
        val ok = IntArray(1)
        GLES20.glGetProgramiv(program, GLES20.GL_LINK_STATUS, ok, 0)
        check(ok[0] != 0) { GLES20.glGetProgramInfoLog(program) }
        return program
    }

    private fun floats(values: FloatArray): FloatBuffer =
        ByteBuffer.allocateDirect(values.size * 4).order(ByteOrder.nativeOrder()).asFloatBuffer().apply {
            put(values)
            position(0)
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

    private const val FRAGMENT = """
        precision mediump float;
        uniform sampler2D picture;
        varying vec2 at;
        void main() { gl_FragColor = vec4(texture2D(picture, at).rgb, 1.0); }
    """
}
