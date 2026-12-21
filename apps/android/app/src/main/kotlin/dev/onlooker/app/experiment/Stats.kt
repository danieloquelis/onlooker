package dev.onlooker.app.experiment

import kotlin.math.asin
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sqrt

/** Numbers collected, then read at points of 100. */
class Series {
    private var values = DoubleArray(1024)
    var count = 0
        private set

    fun add(value: Double) {
        if (count == values.size) values = values.copyOf(count * 2)
        values[count++] = value
    }

    fun clear() { count = 0 }

    /** The value `share` of the way up the sorted values, or NaN with none. */
    fun at(share: Double): Double = sorted().let { if (it.isEmpty()) Double.NaN else it[min(it.size - 1, (share * it.size).toInt())] }

    fun max(): Double = sorted().lastOrNull() ?: Double.NaN

    /** The share of the values within `within` of `centre`. */
    fun shareNear(centre: Double, within: Double): Double {
        if (count == 0) return Double.NaN
        var near = 0
        for (i in 0 until count) if (kotlin.math.abs(values[i] - centre) <= within) near++
        return near.toDouble() / count
    }

    private fun sorted(): DoubleArray = values.copyOf(count).also { it.sort() }
}

/** A pose as ARCore gives it: metres, right-handed, y up; rotation x, y, z, w. */
class Pose(val time: Long, val p: FloatArray, val q: FloatArray)

fun distance(a: FloatArray, b: FloatArray): Double {
    val x = (a[0] - b[0]).toDouble(); val y = (a[1] - b[1]).toDouble(); val z = (a[2] - b[2]).toDouble()
    return sqrt(x * x + y * y + z * z)
}

/**
 * The angle between two rotations, degrees. From asin of the vector part of
 * the rotation between them: acos of the dot product is wrong for small
 * angles (DESIGN.md, "Things to know").
 */
fun angleDegrees(a: FloatArray, b: FloatArray): Double {
    // conj(a) * b, vector part only.
    val ax = -a[0].toDouble(); val ay = -a[1].toDouble(); val az = -a[2].toDouble(); val aw = a[3].toDouble()
    val bx = b[0].toDouble(); val by = b[1].toDouble(); val bz = b[2].toDouble(); val bw = b[3].toDouble()
    val x = aw * bx + ax * bw + ay * bz - az * by
    val y = aw * by - ax * bz + ay * bw + az * bx
    val z = aw * bz + ax * by - ay * bx + az * bw
    val vector = min(1.0, sqrt(x * x + y * y + z * z))
    return Math.toDegrees(2 * asin(vector))
}

/** What a stretch of standing still came to. */
class StillResult(
    val seconds: Double, val frames: Int, val mean: FloatArray, val last: FloatArray,
    val wanderMm: Double, val rmsMm: Double, val driftMm: Double,
    val turnWanderDegrees: Double, val turnDriftDegrees: Double,
    val frameTurnMiddle: Double, val frameTurn95: Double, val frameTurnMax: Double,
    val stepMaxMm: Double,
)

/** The poses of one stretch of standing still. */
class Still {
    private val poses = ArrayList<Pose>()
    val frames get() = poses.size
    val seconds get() = if (poses.size < 2) 0.0 else (poses.last().time - poses.first().time) / 1e9

    fun add(pose: Pose) { poses.add(pose) }

    fun result(): StillResult? {
        if (poses.size < 2) return null
        val mean = FloatArray(3)
        for (pose in poses) for (i in 0..2) mean[i] += pose.p[i] / poses.size
        var wander = 0.0; var squares = 0.0; var turnWander = 0.0; var stepMax = 0.0
        val turns = Series()
        for ((i, pose) in poses.withIndex()) {
            val away = distance(pose.p, mean)
            wander = max(wander, away); squares += away * away
            turnWander = max(turnWander, angleDegrees(poses[0].q, pose.q))
            if (i > 0) {
                turns.add(angleDegrees(poses[i - 1].q, pose.q))
                stepMax = max(stepMax, distance(poses[i - 1].p, pose.p))
            }
        }
        // Drift: the first second's mean place against the last second's.
        val start = meanWhere { it.time - poses.first().time < 1_000_000_000L }
        val end = meanWhere { poses.last().time - it.time < 1_000_000_000L }
        return StillResult(
            seconds, poses.size, mean, poses.last().q,
            wander * 1000, sqrt(squares / poses.size) * 1000, distance(start, end) * 1000,
            turnWander, angleDegrees(poses.first().q, poses.last().q),
            turns.at(0.5), turns.at(0.95), turns.max(), stepMax * 1000,
        )
    }

    private fun meanWhere(keep: (Pose) -> Boolean): FloatArray {
        val mean = FloatArray(3); var n = 0
        for (pose in poses) if (keep(pose)) { for (i in 0..2) mean[i] += pose.p[i]; n++ }
        for (i in 0..2) mean[i] /= max(1, n)
        return mean
    }
}
