import Testing
@testable import OnlookerKit

@Suite struct PhoneProfileTests {
    @Test func knownModel() throws {
        let profile = try #require(PhoneProfile.profile(for: "iPhone16,1"))
        // A 50 mm code on an iPhone 15 Pro (393 points across) is about 302
        // points: 460 pixels per inch at 3 pixels per point, Apple's figures.
        #expect(abs(50 * profile.pointsPerMillimetre(screenWidthPoints: 393) - 460.0 / 25.4 / 3 * 50) < 0.2)
    }

    @Test func leverFromTheDrawing() throws {
        // The iPhone 15 Pro's drawing: the main lens 14.17 mm from the side
        // and 33.41 mm from the top, the display centred on a phone 70.60
        // by 146.61. A fit to the headset's code readings gave [37.5, -23.8].
        let lever = try #require(PhoneProfile.profile(for: "iPhone16,1")).leverMillimetres
        #expect(abs(lever.x - 39.9) < 0.05)
        #expect(abs(lever.y - -21.13) < 0.05)
        #expect(lever.z == 8.25)
    }

    @Test func everyModelOnce() {
        let identifiers = PhoneProfile.known.map(\.identifier)
        #expect(Set(identifiers).count == identifiers.count)
        // The lens is in the top half, on the side away from the screen's
        // centre: x towards the bottom is positive, y is negative.
        for profile in PhoneProfile.known {
            #expect(profile.leverMillimetres.x > 0, "\(profile.name)")
            #expect(profile.leverMillimetres.y < 0, "\(profile.name)")
        }
    }

    @Test func unknownModelHasNoProfile() {
        #expect(PhoneProfile.profile(for: "iPhone99,9") == nil)
    }
}
