import Testing
@testable import OnlookerKit

@Suite struct PhoneProfileTests {
    @Test func knownModel() throws {
        let profile = try #require(PhoneProfile.profile(for: "iPhone16,1"))
        // A 50 mm code on an iPhone 15 Pro is about 302 points across.
        #expect(abs(50 * profile.pointsPerMillimetre - 301.8) < 0.1)
    }

    @Test func unknownModelHasNoProfile() {
        #expect(PhoneProfile.profile(for: "iPhone99,9") == nil)
    }
}
