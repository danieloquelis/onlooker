package dev.onlooker.app.experiment

import android.media.Image
import com.google.ar.core.Frame
import com.google.ar.core.ImageMetadata
import com.google.ar.core.TrackingState
import java.nio.ByteOrder
import java.util.Locale

/**
 * What the experiment measures from ARCore's frames: the camera's rhythm and
 * the frames' times, the tracking of a phone standing still and of one put
 * back where it stood, and the depth. Used on the GL thread only, but for
 * `moved`, which the gyroscope calls.
 */
class Measurements(private val log: ExperimentLog, private val thermal: () -> Int, private val show: (String) -> Unit) {
    private var started = 0L
    private var lastTime = 0L
    private var lastReport = 0L
    private var lastSample = 0L
    private var lastState: TrackingState? = null
    private var lastPose: Pose? = null
    private var intrinsicsLogged = false

    // Since the last report, and over the whole run.
    private val steps = Series(); private val allSteps = Series()
    private val ages = Series(); private val allAges = Series()
    private val agesMonotonic = Series()
    private val stampOffsets = Series()
    private var frames = 0; private var allFrames = 0
    private var tracked = 0
    private var jumps = 0

    private var exposureMs = Double.NaN; private var skewMs = Double.NaN; private var sensorOffsetMs = Double.NaN

    // Depth.
    private var lastDepthTime = 0L
    private var depthImages = 0
    private val depthAges = Series()
    private var depthText = "none yet"
    private var depthFields: Array<Pair<String, Any?>> = emptyArray()
    private var depthShare = Double.NaN

    // Standing still. The gyroscope says when: ARCore is not asked about itself.
    @Volatile private var lastMoved = Long.MAX_VALUE
    private var still = Still()
    private var lastStill: StillResult? = null
    private var lastStillText = "none yet: stand the phone still for 10 s"
    private var returnText = ""

    /** The gyroscope saw the phone move, at this time on the clock since boot. */
    fun moved(time: Long) { lastMoved = time }

    // The motion sensors between two `motion` lines. Written on the
    // sensors' thread, read and cleared on the drawing thread.
    private val motionLock = Any()
    private var turnMax = 0.0
    private var turnSquares = 0.0
    private var turns = 0
    private val turnNet = DoubleArray(3)
    private var lastTurn = 0L
    private val pull = DoubleArray(3)
    private val pullSquares = DoubleArray(3)
    private var pulls = 0
    private var lastMotion = 0L

    /** One gyroscope reading: the turn rates about the phone's axes, rad/s, and its time, ns. */
    fun turned(x: Float, y: Float, z: Float, time: Long) = synchronized(motionLock) {
        val rate = Math.sqrt((x * x + y * y + z * z).toDouble())
        if (rate > turnMax) turnMax = rate
        turnSquares += rate * rate
        turns++
        if (lastTurn != 0L) ((time - lastTurn) / 1e9).let { turnNet[0] += x * it; turnNet[1] += y * it; turnNet[2] += z * it }
        lastTurn = time
    }

    /** One accelerometer reading, m/s2, gravity included. */
    fun pulled(x: Float, y: Float, z: Float) = synchronized(motionLock) {
        pull[0] += x.toDouble(); pull[1] += y.toDouble(); pull[2] += z.toDouble()
        pullSquares[0] += x.toDouble() * x; pullSquares[1] += y.toDouble() * y; pullSquares[2] += z.toDouble() * z
        pulls++
    }

    /**
     * One `motion` line a second: what the motion sensors saw in it (the
     * highest and the root-mean-square turn rate, rad/s; the turn it
     * adds up to about each of the phone's axes, radians; how much the
     * acceleration wavered about its mean, m/s2), and where ARCore says
     * the lens is, metres, or nothing while it does not track.
     */
    private fun motion(nowSinceBoot: Long, place: FloatArray?) {
        if (nowSinceBoot - lastMotion < MOTION) return
        lastMotion = nowSinceBoot
        val fields = synchronized(motionLock) {
            var waver = 0.0
            if (pulls > 0) for (i in 0..2) waver += pullSquares[i] / pulls - (pull[i] / pulls) * (pull[i] / pulls)
            val made = arrayOf<Pair<String, Any?>>(
                "after" to (nowSinceBoot - started) / 1e9, "turnMax" to turnMax,
                "turnRms" to (if (turns > 0) Math.sqrt(turnSquares / turns) else 0.0),
                "pullWaver" to Math.sqrt(waver.coerceAtLeast(0.0)), "turns" to turns, "pulls" to pulls,
                "netX" to turnNet[0], "netY" to turnNet[1], "netZ" to turnNet[2],
            )
            turnMax = 0.0; turnSquares = 0.0; turns = 0; turnNet.fill(0.0)
            pull.fill(0.0); pullSquares.fill(0.0); pulls = 0
            made
        }
        log.line("motion", *fields, "x" to place?.get(0), "y" to place?.get(1), "z" to place?.get(2))
    }

    fun onFrame(frame: Frame, nowSinceBoot: Long, nowMonotonic: Long) {
        val time = frame.timestamp
        if (time == 0L || time == lastTime) return
        if (started == 0L) { started = nowSinceBoot; lastReport = nowSinceBoot; lastSample = nowSinceBoot }

        if (lastTime != 0L) ((time - lastTime) / 1e6).let { steps.add(it); allSteps.add(it) }
        lastTime = time
        frames++; allFrames++
        ((nowSinceBoot - time) / 1e6).let { ages.add(it); allAges.add(it) }
        agesMonotonic.add((nowMonotonic - time) / 1e6)
        stampOffsets.add((time - frame.androidCameraTimestamp) / 1e6)

        val camera = frame.camera
        val state = camera.trackingState
        if (state != lastState) {
            log.line("tracking", "state" to state.name, "why" to camera.trackingFailureReason.name,
                "after" to (nowSinceBoot - started) / 1e9)
            lastState = state
            lastPose = null
        }
        if (state == TrackingState.TRACKING) {
            tracked++
            if (!intrinsicsLogged) {
                intrinsicsLogged = true
                val image = camera.imageIntrinsics; val texture = camera.textureIntrinsics
                log.line("lens",
                    "imageFocal" to image.focalLength, "imageCentre" to image.principalPoint,
                    "imageWidth" to image.imageDimensions[0], "imageHeight" to image.imageDimensions[1],
                    "textureFocal" to texture.focalLength, "textureCentre" to texture.principalPoint,
                    "textureWidth" to texture.imageDimensions[0], "textureHeight" to texture.imageDimensions[1])
            }
            val pose = camera.pose.let { Pose(time, it.translation, it.rotationQuaternion) }
            lastPose?.let { before ->
                val step = distance(before.p, pose.p) * 1000
                if (step > Marks.JUMP_MM) {
                    jumps++
                    log.line("jump", "mm" to step, "degrees" to angleDegrees(before.q, pose.q), "still" to isStill(time))
                }
            }
            lastPose = pose
            if (isStill(time)) still.add(pose) else endStill()
            motion(nowSinceBoot, pose.p)
        } else {
            endStill()
            motion(nowSinceBoot, null)
        }

        depthSeen(frame, time)
        if (nowSinceBoot - lastSample >= SAMPLE) {
            lastSample = nowSinceBoot
            metadata(frame, time)
            depthSample(frame)
        }
        if (nowSinceBoot - lastReport >= REPORT) {
            report((nowSinceBoot - lastReport) / 1e9)
            lastReport = nowSinceBoot
        }
    }

    /** The run is over: the stretch of standing still in hand counts, and the whole run's figures are logged. */
    fun finish() {
        endStill()
        if (allFrames == 0) return
        val middle = allSteps.at(0.5)
        log.line("summary", "frames" to allFrames,
            "stepMiddle" to middle, "step5" to allSteps.at(0.05), "step95" to allSteps.at(0.95), "stepMax" to allSteps.max(),
            "stepsNearMiddle" to allSteps.shareNear(middle, Marks.STEP_WAVER_MS),
            "ageMiddle" to allAges.at(0.5), "age5" to allAges.at(0.05), "age95" to allAges.at(0.95), "ageMax" to allAges.max(),
            "jumps" to jumps)
    }

    private fun isStill(frameTime: Long) = frameTime - lastMoved > STILL_AFTER

    private fun endStill() {
        val result = if (still.seconds >= STILL_WORTH) still.result() else null
        still = Still()
        result ?: return
        logStill("still", result)
        lastStillText = stillText(result)
        // Against the stretch before, not the first: a correction of the map in between moves every place.
        lastStill?.let { before ->
            val mm = distance(before.mean, result.mean) * 1000
            val degrees = angleDegrees(before.last, result.last)
            val pass = mm <= Marks.RETURN_MM && degrees <= Marks.RETURN_DEGREES
            log.line("return", "mm" to mm, "degrees" to degrees, "pass" to pass)
            returnText = String.format(Locale.ROOT, "back where it stood before: %.1f mm, %.2f deg %s", mm, degrees, mark(pass))
        }
        lastStill = result
    }

    private fun logStill(what: String, r: StillResult) = log.line(what,
        "seconds" to r.seconds, "frames" to r.frames, "at" to r.mean, "facing" to r.last,
        "wanderMm" to r.wanderMm, "rmsMm" to r.rmsMm, "driftMm" to r.driftMm,
        "turnWander" to r.turnWanderDegrees, "turnDrift" to r.turnDriftDegrees,
        "frameTurnMiddle" to r.frameTurnMiddle, "frameTurn95" to r.frameTurn95, "frameTurnMax" to r.frameTurnMax,
        "stepMaxMm" to r.stepMaxMm,
        "pass" to stillPasses(r))

    private fun stillPasses(r: StillResult) = r.wanderMm <= Marks.STILL_WANDER_MM &&
        r.turnWanderDegrees <= Marks.STILL_TURN_WANDER_DEGREES &&
        r.frameTurn95 <= Marks.STILL_TURN_DEGREES && r.stepMaxMm <= Marks.JUMP_MM

    private fun stillText(r: StillResult) = String.format(Locale.ROOT,
        "%.0f s: wander %.2f mm, turn wander %.3f deg, frame turn %.4f deg (95 in 100) %s",
        r.seconds, r.wanderMm, r.turnWanderDegrees, r.frameTurn95, mark(stillPasses(r)))

    private fun metadata(frame: Frame, time: Long) {
        try {
            val data = frame.imageMetadata
            exposureMs = data.getLong(ImageMetadata.SENSOR_EXPOSURE_TIME) / 1e6
            sensorOffsetMs = (time - data.getLong(ImageMetadata.SENSOR_TIMESTAMP)) / 1e6
            skewMs = data.getLong(ImageMetadata.SENSOR_ROLLING_SHUTTER_SKEW) / 1e6
        } catch (e: Exception) {
            // Not there for this frame, or not on this phone: the figures stay as they were.
        }
    }

    /** Every frame: is there a new depth image, and how old is it against the frame. */
    private fun depthSeen(frame: Frame, time: Long) {
        try {
            frame.acquireDepthImage16Bits().use { image ->
                if (image.timestamp != lastDepthTime) {
                    lastDepthTime = image.timestamp
                    depthImages++
                    depthAges.add((time - image.timestamp) / 1e6)
                }
            }
        } catch (e: Exception) {
            // No depth yet, or depth is off.
        }
    }

    /** Once a second: what the depth images hold. */
    private fun depthSample(frame: Frame) {
        try {
            val smooth = frame.acquireDepthImage16Bits().use { distances(it) }
            val raw = frame.acquireRawDepthImage16Bits().use { distances(it) }
            val sure = frame.acquireRawDepthConfidenceImage().use { image ->
                val plane = image.planes[0]; val buffer = plane.buffer
                var count = 0
                for (y in 0 until image.height) for (x in 0 until image.width) {
                    if ((buffer.get(y * plane.rowStride + x * plane.pixelStride).toInt() and 0xFF) >= 128) count++
                }
                count.toDouble() / (image.width * image.height)
            }
            depthShare = smooth.share
            depthFields = arrayOf(
                "depthWidth" to smooth.width, "depthHeight" to smooth.height,
                "depthShare" to smooth.share, "depthCentre" to smooth.centre, "depthMiddle" to smooth.middle,
                "rawWidth" to raw.width, "rawHeight" to raw.height,
                "rawShare" to raw.share, "rawCentre" to raw.centre, "rawSure" to sure)
            depthText = String.format(Locale.ROOT, "%dx%d, %.0f%% filled, centre %.2f m; raw %.0f%% filled, %.0f%% sure",
                smooth.width, smooth.height, smooth.share * 100, smooth.centre, raw.share * 100, sure * 100)
        } catch (e: Exception) {
            // No depth yet, or depth is off.
        }
    }

    private class Distances(val width: Int, val height: Int, val share: Double, val centre: Double, val middle: Double)

    /** A depth image's distances, metres: millimetres in 16 bits, 0 for none. Rows by the image's own stride. */
    private fun distances(image: Image): Distances {
        val plane = image.planes[0]
        val buffer = plane.buffer.order(ByteOrder.LITTLE_ENDIAN)
        fun at(x: Int, y: Int) = buffer.getShort(y * plane.rowStride + x * plane.pixelStride).toInt() and 0xFFFF
        val all = Series()
        for (y in 0 until image.height) for (x in 0 until image.width) at(x, y).let { if (it != 0) all.add(it / 1000.0) }
        return Distances(image.width, image.height, all.count.toDouble() / (image.width * image.height),
            at(image.width / 2, image.height / 2) / 1000.0, all.at(0.5))
    }

    private fun report(seconds: Double) {
        val perSecond = frames / seconds
        val middle = steps.at(0.5)
        val near = steps.shareNear(middle, Marks.STEP_WAVER_MS)
        val depthPerSecond = depthImages / seconds
        val now = still.takeIf { it.seconds >= STILL_WORTH }?.result()
        log.line("counts", "seconds" to seconds, "frames" to frames, "aSecond" to perSecond, "tracked" to tracked,
            "stepMiddle" to middle, "step5" to steps.at(0.05), "step95" to steps.at(0.95), "stepsNearMiddle" to near,
            "ageMiddle" to ages.at(0.5), "age5" to ages.at(0.05), "age95" to ages.at(0.95),
            "ageMonotonicMiddle" to agesMonotonic.at(0.5),
            "stampAfterCameras" to stampOffsets.at(0.5), "stampAfterSensors" to sensorOffsetMs,
            "exposureMs" to exposureMs, "shutterSkewMs" to skewMs,
            "depthASecond" to depthPerSecond, "depthAgeMiddle" to depthAges.at(0.5),
            *depthFields,
            "jumps" to jumps, "thermal" to thermal(), "stillSeconds" to still.seconds)
        now?.let { logStill("stillSoFar", it) }

        show(buildString {
            append(String.format(Locale.ROOT, "frames: %.1f a second %s\n", perSecond, mark(perSecond >= Marks.FRAMES_A_SECOND_MIN)))
            append(String.format(Locale.ROOT, "step: %.2f ms, %.0f%% within %.0f ms %s\n", middle, near * 100, Marks.STEP_WAVER_MS, mark(near >= 0.9)))
            append(String.format(Locale.ROOT, "age: %.1f ms, %.1f at 95 in 100 %s\n", ages.at(0.5), ages.at(0.95), mark(ages.at(0.95) <= Marks.AGE_MS_MAX)))
            append(String.format(Locale.ROOT, "exposure %.1f ms, shutter skew %.1f ms\n", exposureMs, skewMs))
            append("tracking: ${lastState?.name}, jumps $jumps\n")
            append("still now: ").append(now?.let(::stillText) ?: String.format(Locale.ROOT, "%.0f s", still.seconds)).append('\n')
            append("still before: ").append(lastStillText).append('\n')
            if (returnText.isNotEmpty()) append(returnText).append('\n')
            append(String.format(Locale.ROOT, "depth: %.1f a second %s\n", depthPerSecond, mark(depthPerSecond >= Marks.DEPTH_A_SECOND_MIN)))
            append("depth: ").append(depthText).append(' ').append(mark(depthShare >= Marks.DEPTH_SHARE_MIN))
        })

        steps.clear(); ages.clear(); agesMonotonic.clear(); stampOffsets.clear(); depthAges.clear()
        frames = 0; tracked = 0; depthImages = 0
    }

    private fun mark(pass: Boolean) = if (pass) "[pass]" else "[FAIL]"

    private companion object {
        /** The experiment's own periods, chosen: a report every 5 s, the dearer readings once a second. */
        const val REPORT = 5_000_000_000L
        const val SAMPLE = 1_000_000_000L
        /** A `motion` line this often. */
        const val MOTION = 1_000_000_000L
        /** The phone counts as standing still this long after the gyroscope last saw it move. */
        const val STILL_AFTER = 1_500_000_000L
        /** A stretch of standing still is judged from this many seconds on. */
        const val STILL_WORTH = 10.0
    }
}
