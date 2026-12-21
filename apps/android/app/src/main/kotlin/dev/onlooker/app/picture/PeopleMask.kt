package dev.onlooker.app.picture

import android.content.Context
import android.os.Process
import android.util.Log
import com.google.ar.core.Frame
import com.google.ar.core.exceptions.NotYetAvailableException
import java.util.concurrent.ConcurrentLinkedQueue
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong

/**
 * People in front of content, a trial. It is off unless the app is started
 * with `--es people head` or `--es people <metres>` (README.md, "People in
 * front of content").
 *
 * The phone has no depth of its own for a person. Every person it sees is
 * taken to stand as far from its lens as the headset says the wearer's head
 * is (PhoneLink.Wearer), or `metres` where the headset does not
 * say, and is shown in front of content that is farther (PROTOCOL.md,
 * "Distances"). Set once, before the first pairing: the phone asks the
 * headset for distances only while the trial is on.
 */
object PeopleInFront {
    @Volatile var on = false

    /** The distance for pictures the headset gives none for, metres; 0: such pictures are left as they are. */
    @Volatile var metres = 0f

    /** Reads the start option: `head`, or a number of metres over 0. Anything else: off. */
    fun set(option: String?) {
        metres = option?.toFloatOrNull()?.takeIf { it > 0f } ?: 0f
        on = option == "head" || metres > 0f
    }
}

/**
 * Makes the people masks of key images (PersonSegmenter), on a thread of
 * its own. A key image that comes while the one before is being worked on
 * gets no mask: about one in fifty on a Galaxy S24 (README.md).
 *
 * `ask` and `take` are called on the drawing thread.
 */
class PeopleMask(context: Context) : AutoCloseable {
    /** The mask of the key image taken at `time`. */
    class Made(val time: Double, val mask: PersonSegmenter.Mask)

    /** Masks made, and key images that got none. */
    val made = AtomicLong()
    val missed = AtomicLong()

    // At the default priority Android moves the thread to the slow cores
    // after a few seconds, and a mask then takes twice as long.
    private val worker = Executors.newSingleThreadExecutor { work ->
        Thread({
            Process.setThreadPriority(Process.THREAD_PRIORITY_DISPLAY)
            work.run()
        }, "onlooker-people")
    }
    private val segmenter = PersonSegmenter(context)
    private val busy = AtomicBoolean(false)
    private val ready = ConcurrentLinkedQueue<Made>()
    @Volatile private var failed = false

    /** Asks for the mask of this frame's camera image, the key image taken at `time` (phone clock, seconds). */
    fun ask(frame: Frame, time: Double) {
        if (failed) return
        if (!busy.compareAndSet(false, true)) {
            missed.incrementAndGet()
            return
        }
        val image = try {
            frame.acquireCameraImage()
        } catch (e: NotYetAvailableException) {
            busy.set(false)
            return
        }
        worker.execute {
            try {
                ready.add(Made(time, segmenter.mask(image, (time * 1000).toLong())))
                made.incrementAndGet()
            } catch (e: Exception) {
                // The model did not load or broke: the pictures go on without masks.
                failed = true
                Log.e(TAG, "no people mask: $e")
            } finally {
                image.close()
                busy.set(false)
            }
        }
    }

    /** The next mask that is ready, or null. */
    fun take(): Made? = ready.poll()

    override fun close() {
        worker.execute { segmenter.close() }
        worker.shutdown()
    }

    private companion object {
        const val TAG = "OnlookerPeople"
    }
}
