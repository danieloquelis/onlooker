package dev.onlooker.app.tracking

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class StillHoldTest {
    private val second = 1_000_000_000L
    private val quiet = 0.0025f
    private val hand = 0.03f

    // `seconds` of gyroscope readings at one turn rate, 100 a second, from `from`; gives the time after them.
    private fun turn(rule: StillRule, from: Long, seconds: Int, rate: Float): Long {
        for (i in 0 until seconds * 100) rule.turned(rate, 0f, 0f, from + i * (second / 100))
        return from + seconds * second
    }

    // The rule closes a second when a reading of the next one comes.
    private fun close(rule: StillRule, time: Long, rate: Float) = rule.turned(rate, 0f, 0f, time)

    private val level = floatArrayOf(0f, 0f, 0f, 1f)
    private fun at(x: Float) = floatArrayOf(x, 0f, 0f)

    @Test fun itStartsAsMovedAndThreeQuietSecondsMakeItStill() {
        val rule = StillRule()
        assertFalse(rule.still)
        var t = turn(rule, 0, 2, quiet)
        close(rule, t, quiet)
        assertFalse(rule.still)
        t = turn(rule, t, 1, quiet)
        close(rule, t, quiet)
        assertTrue(rule.still)
    }

    @Test fun twoShakenSecondsOnATripodDoNotCountAsAMove() {
        val rule = StillRule()
        var t = turn(rule, 0, 4, quiet)
        t = turn(rule, t, 2, hand)
        t = turn(rule, t, 2, quiet)
        close(rule, t, quiet)
        assertTrue(rule.still)
    }

    @Test fun threeSecondsInAHandAreAMove() {
        val rule = StillRule()
        var t = turn(rule, 0, 4, quiet)
        t = turn(rule, t, 3, hand)
        close(rule, t, hand)
        assertFalse(rule.still)
    }

    @Test fun aGapInTheReadingsIsNotAQuietSecond() {
        val rule = StillRule()
        var t = turn(rule, 0, 2, quiet)
        t = turn(rule, t + 5 * second, 2, quiet)
        close(rule, t, quiet)
        assertFalse(rule.still)
    }

    @Test fun theTrackersWanderingDoesNotReachThePoseWhileThePhoneStands() {
        val rule = StillRule()
        val hold = StillHold(rule)
        val t = turn(rule, 0, 4, quiet)
        val first = hold.pose(t, at(1f), level)
        assertTrue(hold.holding)
        assertEquals(1f, first.first[0], 0f)
        val later = hold.pose(t + second / 30, at(1.4f), level)
        assertEquals(1f, later.first[0], 1e-6f)
        assertEquals(0.4f, hold.wander, 1e-6f)
    }

    @Test fun afterAMoveThePoseGoesOnFromWhereItWasHeld() {
        val rule = StillRule()
        val hold = StillHold(rule)
        var t = turn(rule, 0, 4, quiet)
        hold.pose(t, at(1f), level)
        // The tracker wanders 0.4 m while the phone stands.
        hold.pose(t + second, at(1.4f), level)
        // The phone moves 0.1 m in a hand; the rule sees it three seconds on.
        t = turn(rule, t + second, 3, hand)
        close(rule, t, hand)
        val moved = hold.pose(t, at(1.5f), level)
        assertFalse(hold.holding)
        assertEquals(1, hold.releases)
        assertEquals(1.1f, moved.first[0], 1e-5f)
    }

    @Test fun aTurnOfTheTrackersWorldIsTakenOutToo() {
        val rule = StillRule()
        val hold = StillHold(rule)
        var t = turn(rule, 0, 4, quiet)
        hold.pose(t, at(1f), level)
        // The tracker's world turns a quarter about y while the phone stands.
        val h = Math.sqrt(0.5).toFloat()
        val quarter = floatArrayOf(0f, h, 0f, h)
        hold.pose(t + second, floatArrayOf(0f, 0f, -1f), quarter)
        t = turn(rule, t + second, 3, hand)
        close(rule, t, hand)
        val moved = hold.pose(t, floatArrayOf(0f, 0f, -1f), quarter)
        assertEquals(1f, moved.first[0], 1e-5f)
        assertEquals(0f, moved.first[2], 1e-5f)
        assertEquals(1f, Math.abs(moved.second[3]), 1e-5f)
    }
}
