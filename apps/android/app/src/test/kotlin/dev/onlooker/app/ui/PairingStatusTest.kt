package dev.onlooker.app.ui

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PairingStatusTest {
    private fun state(
        link: LinkState = LinkState.WAITING, headset: HeadsetPairing = HeadsetPairing.UNKNOWN, again: Boolean = false,
        linedUp: Boolean = false, cantSee: Boolean = false,
    ) = PairingState("code", 64.0, link, headset, again, linedUp, cantSee, showDone = false)

    @Test fun noNetworkComesFirst() {
        val s = state(LinkState.NO_NETWORK, linedUp = true, cantSee = true).status()
        assertEquals("Join a Wi-Fi network", s.text)
        assertEquals(StatusTone.WARNING, s.tone)
    }

    @Test fun waitingForAHeadsetPulses() {
        val s = state().status()
        assertEquals("Looking for the headset", s.text)
        assertEquals(StatusTone.BRAND, s.tone)
        assertTrue(s.pulses)
    }

    @Test fun theHeadsetsOwnStateIsFollowed() {
        assertEquals("Headset found · hold still", state(LinkState.CONNECTED, HeadsetPairing.WAITING).status().text)
        val lining = state(LinkState.CONNECTED, HeadsetPairing.LINING_UP).status()
        assertEquals("Lining up · hold still", lining.text)
        assertEquals(StatusTone.LIVE, lining.tone)
        assertTrue(lining.pulses)
        assertEquals("Headset found · hold still", state(LinkState.CONNECTED, HeadsetPairing.LOCKED).status().text)
    }

    @Test fun pairingAgainWaitsForTheHeadsetToSeeTheCode() {
        assertEquals(
            "Waiting for the headset to see the code",
            state(LinkState.RECEIVING, HeadsetPairing.LOCKED, again = true).status().text,
        )
        val done = state(LinkState.RECEIVING, HeadsetPairing.LOCKED, again = true, linedUp = true).status()
        assertEquals("Lined up", done.text)
        assertFalse(done.pulses)
    }

    @Test fun aCameraThatCantSeeSaysSoOverTheHeadsetsState() {
        val s = state(LinkState.CONNECTED, HeadsetPairing.LINING_UP, cantSee = true).status()
        assertEquals("The camera can't see enough", s.text)
        assertEquals(StatusTone.WARNING, s.tone)
        assertFalse(s.pulses)
    }

    @Test fun aHeadsetThatDoesNotSayGoesByTheLink() {
        assertEquals("Headset found · hold still", state(LinkState.CONNECTED).status().text)
        assertEquals("Headset found", state(LinkState.RECEIVING).status().text)
    }
}
