package dev.onlooker.app.session

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class TrackerStepsTest {
    private fun at(x: Float) = floatArrayOf(x, 0f, 0f)

    // A hand moving 2 mm a frame along x, with `extra` added at frame `where`.
    private fun walk(steps: TrackerSteps, frames: Int, where: Int, extra: Float): Int {
        var x = 0f
        var jumps = 0
        for (i in 0 until frames) {
            x += 0.002f
            if (i == where) x += extra
            if (steps.add(at(x))) jumps++
        }
        return jumps
    }

    @Test fun aSteadyHandIsNeitherAJumpNorAShift() {
        val steps = TrackerSteps()
        assertEquals(0, walk(steps, 60, -1, 0f))
        assertEquals(0, steps.jumps)
        assertEquals(0f, steps.shift, 0f)
    }

    @Test fun aLargeStepIsOneJumpNotTwo() {
        val steps = TrackerSteps()
        assertEquals(1, walk(steps, 60, 30, 0.05f))
        assertEquals(1, steps.jumps)
    }

    @Test fun aSmallCorrectionAddsToTheShiftWithoutAJump() {
        val steps = TrackerSteps()
        assertEquals(0, walk(steps, 60, 30, 0.010f))
        // The step judged is the whole of it: the hand's 2 mm and the correction's 10.
        assertEquals(0.012f, steps.shift, 0.0005f)
    }

    @Test fun correctionsThereAndBackCancel() {
        val steps = TrackerSteps()
        var x = 0f
        for (i in 0 until 90) {
            if (i == 30) x += 0.010f
            if (i == 60) x -= 0.010f
            steps.add(at(x))
        }
        assertEquals(0f, steps.shift, 0.0005f)
    }

    @Test fun correctionsTheSameWayAddUpPastTheMark() {
        val steps = TrackerSteps()
        var x = 0f
        for (i in 0 until 120) {
            if (i % 30 == 15) x += 0.008f
            steps.add(at(x))
        }
        assertTrue(steps.shift > TrackerSteps.SHIFT_TOLD_METRES)
        assertEquals(0, steps.jumps)
    }

    @Test fun clearStartsTheSumAgain() {
        val steps = TrackerSteps()
        walk(steps, 60, 30, 0.010f)
        steps.clear()
        assertEquals(0f, steps.shift, 0f)
    }

    @Test fun aFrameThatDoesNotTrackBreaksTheRow() {
        val steps = TrackerSteps()
        steps.add(at(0f))
        steps.add(at(0.002f))
        assertFalse(steps.add(null))
        // Far from where it was: not a jump, since nothing before counts.
        assertFalse(steps.add(at(1f)))
        assertFalse(steps.add(at(1.002f)))
        assertEquals(0, steps.jumps)
        assertEquals(0f, steps.shift, 0f)
    }
}
