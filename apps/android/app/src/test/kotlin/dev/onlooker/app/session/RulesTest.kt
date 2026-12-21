package dev.onlooker.app.session

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class RulesTest {
    @Test fun theCameraHintWaitsForTheDelay() {
        val hint = CameraHint()
        assertFalse(hint.cantSee(tracking = false, now = 10.0))
        assertFalse(hint.cantSee(tracking = false, now = 10.0 + CameraHint.DELAY - 0.1))
        assertTrue(hint.cantSee(tracking = false, now = 10.0 + CameraHint.DELAY))
    }

    @Test fun trackingClearsTheCameraHintAndItsWait() {
        val hint = CameraHint()
        hint.cantSee(false, 0.0)
        assertTrue(hint.cantSee(false, 5.0))
        assertFalse(hint.cantSee(true, 5.1))
        assertFalse(hint.cantSee(false, 5.2))
        assertFalse(hint.cantSee(false, 5.2 + CameraHint.DELAY - 0.1))
    }

    @Test fun theCodeGoesAfterANewLockAndTheHold() {
        val again = PairAgain()
        again.ask(locks = 3)
        assertTrue(again.asked)
        // Still the old lock: the code stays.
        assertFalse(again.tick(locked = true, locks = 3, now = 0.0))
        assertFalse(again.linedUp)
        // Lining up again.
        assertFalse(again.tick(locked = false, locks = 3, now = 1.0))
        assertFalse(again.tick(locked = true, locks = 4, now = 2.0))
        assertTrue(again.linedUp)
        assertFalse(again.tick(locked = true, locks = 4, now = 2.0 + PairAgain.HOLD - 0.1))
        assertTrue(again.tick(locked = true, locks = 4, now = 2.0 + PairAgain.HOLD))
        assertFalse(again.asked)
        assertFalse(again.linedUp)
    }

    @Test fun aHeadsetThatDoesNotCountItsLocksLeavesTheCodeUp() {
        val again = PairAgain()
        again.ask(locks = null)
        assertFalse(again.tick(locked = true, locks = null, now = 0.0))
        assertFalse(again.tick(locked = true, locks = 5, now = 100.0))
        assertTrue(again.asked)
        again.done()
        assertFalse(again.asked)
    }

    @Test fun nothingHappensUnasked() {
        val again = PairAgain()
        assertFalse(again.tick(locked = true, locks = 9, now = 0.0))
        assertFalse(again.linedUp)
    }

    @Test fun shownPicturesGiveARateAndAMeanDelay() {
        val shown = ShownPictures()
        // Thirty a second for a second, each 50 ms late.
        for (i in 0 until 30) shown.add(i / 30.0, 0.050)
        // Read just after the last one: fifteen fall in the half second.
        val (rate, delay) = shown.read(29 / 30.0 + 0.01)
        assertEquals(30, rate)
        assertEquals(50, delay)
    }

    @Test fun noPicturesGiveZero() {
        val shown = ShownPictures()
        shown.add(0.0, 0.05)
        assertEquals(0 to 0, shown.read(10.0))
    }
}
