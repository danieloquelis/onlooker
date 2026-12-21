package dev.onlooker.app.experiment

import android.content.Context
import android.util.Log
import java.io.File
import java.io.Writer
import java.util.Locale

/** An experiment's log: one JSON line for each thing, to logcat (tag OnlookerExperiment) and a file named after the experiment. */
class ExperimentLog(context: Context, name: String = "arcore") {
    val file: File = File(context.getExternalFilesDir(null), "experiment").apply { mkdirs() }
        .let { File(it, "$name-${System.currentTimeMillis()}.jsonl") }
    private val writer: Writer = file.bufferedWriter()

    @Synchronized
    fun line(what: String, vararg fields: Pair<String, Any?>) {
        val text = buildString {
            append("{\"what\":\"").append(what).append('"')
            for ((name, value) in fields) append(",\"").append(name).append("\":").append(json(value))
            append('}')
        }
        Log.i(TAG, text)
        writer.write(text); writer.write("\n"); writer.flush()
    }

    @Synchronized
    fun close() = writer.close()

    private fun json(value: Any?): String = when (value) {
        null -> "null"
        is Double -> if (value.isNaN() || value.isInfinite()) "null" else String.format(Locale.ROOT, "%.4f", value)
        is Float -> json(value.toDouble())
        is Number, is Boolean -> value.toString()
        is FloatArray -> value.joinToString(",", "[", "]") { json(it) }
        else -> "\"" + value.toString().replace("\\", "\\\\").replace("\"", "'") + "\""
    }

    companion object { const val TAG = "OnlookerExperiment" }
}
