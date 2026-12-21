package dev.onlooker.app.picture

import dev.onlooker.app.core.PhoneLink
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PeopleInFrontTest {
    @After fun off() = PeopleInFront.set(null)

    @Test fun offWithoutTheStartOption() {
        PeopleInFront.set(null)
        assertFalse(PeopleInFront.on)
        assertEquals(0f, PeopleInFront.metres)
    }

    @Test fun headTurnsItOnWithNoDistanceOfItsOwn() {
        PeopleInFront.set("head")
        assertTrue(PeopleInFront.on)
        assertEquals(0f, PeopleInFront.metres)
    }

    @Test fun aNumberOfMetresTurnsItOnWithThatDistance() {
        PeopleInFront.set("1.5")
        assertTrue(PeopleInFront.on)
        assertEquals(1.5f, PeopleInFront.metres)
    }

    @Test fun nothingElseTurnsItOn() {
        for (option in listOf("", "on", "0", "-2", "NaN", "far")) {
            PeopleInFront.set(option)
            assertFalse(option, PeopleInFront.on)
            assertEquals(option, 0f, PeopleInFront.metres)
        }
    }

    @Test fun theHeadsDistanceIsAlongTheLensLook() {
        // The lens looks along -z: a head in front of it has a negative z.
        assertEquals(1.5f, PhoneLink.Wearer(12.5, 0.25f, 0.75f, -1.5f).metres)
        assertTrue(PhoneLink.Wearer(12.5, 0f, 0f, 0.4f).metres < 0f)
    }
}
