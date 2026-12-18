package dev.onlooker.app.session

import java.io.File
import java.io.FileOutputStream
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * The phone's log of one run of the app: one JSON object on each line,
 * `{"t":"<type>","pt":<phone clock>,...}`, as the headset's take log has
 * it (docs/DEVELOPING.md, "Take logs"). For working out afterwards what
 * happened in a take.
 *
 * Lines may be written from any thread. Each goes to the file at once, so
 * the log is whole up to the moment the app dies. A line that cannot be
 * written is dropped: the log never stops a take.
 */
class TakeLog private constructor(private val out: FileOutputStream, val file: File, private val clock: () -> Double) :
    AutoCloseable {
    private val lock = Any()
    private var closed = false

    fun write(type: String, vararg fields: Pair<String, Any?>) = writeAt(type, clock(), *fields)

    /** A line for something that happened at `pt` on the phone's clock. */
    fun writeAt(type: String, pt: Double, vararg fields: Pair<String, Any?>) {
        val bytes = (line(type, pt, *fields) + "\n").toByteArray()
        synchronized(lock) {
            if (closed) return
            try {
                out.write(bytes)
            } catch (_: java.io.IOException) {
            }
        }
    }

    override fun close() = synchronized(lock) {
        closed = true
        try {
            out.close()
        } catch (_: java.io.IOException) {
        }
    }

    companion object {
        /**
         * A log in `folder`, named for the moment it opens. Null if the
         * file cannot be made.
         */
        fun open(folder: File, clock: () -> Double): TakeLog? = try {
            folder.mkdirs()
            val name = "take-" + SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(Date()) + ".jsonl"
            val file = File(folder, name)
            TakeLog(FileOutputStream(file, true), file, clock)
        } catch (_: java.io.IOException) {
            null
        }

        /**
         * One line, without its line end. True and false stay so, whole
         * numbers are plain, others have six decimals (0 if not a number
         * at all), and anything else is text in quotes.
         */
        fun line(type: String, pt: Double, vararg fields: Pair<String, Any?>): String {
            val s = StringBuilder()
            s.append("{\"t\":").append(quoted(type)).append(",\"pt\":").append(number(pt))
            for ((name, value) in fields) s.append(',').append(quoted(name)).append(':').append(
                when (value) {
                    is Boolean -> value.toString()
                    is Byte, is Short, is Int, is Long -> value.toString()
                    is Float -> number(value.toDouble())
                    is Double -> number(value)
                    else -> quoted(value.toString())
                },
            )
            return s.append('}').toString()
        }

        private fun number(v: Double): String = if (v.isNaN() || v.isInfinite()) "0" else String.format(Locale.US, "%.6f", v)

        private fun quoted(text: String): String {
            val s = StringBuilder("\"")
            for (c in text) when {
                c == '"' -> s.append("\\\"")
                c == '\\' -> s.append("\\\\")
                c == '\n' -> s.append("\\n")
                c == '\r' -> s.append("\\r")
                c == '\t' -> s.append("\\t")
                c < ' ' -> s.append(String.format(Locale.US, "\\u%04x", c.code))
                else -> s.append(c)
            }
            return s.append('"').toString()
        }
    }
}
