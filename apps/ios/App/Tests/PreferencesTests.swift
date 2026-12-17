import OnlookerKit
import Testing
@testable import Onlooker

@Suite struct PreferencesTests {
    @Test func aPhoneWithADepthSensorHasEveryChoice() {
        #expect(RealInFront.available(with: [.people, .scene]) == [.never, .people, .depth])
        #expect(RealInFront.depth.available(with: [.people, .scene]) == .depth)
    }

    @Test func withoutADepthSensorByDepthIsPeopleAlwaysInFront() {
        #expect(RealInFront.available(with: .people) == [.never, .people])
        #expect(RealInFront.depth.available(with: .people) == .people)
    }

    @Test func withoutAPersonMaskOnlyNever() {
        #expect(RealInFront.available(with: []) == [.never])
        #expect(RealInFront.depth.available(with: []) == .never)
        #expect(RealInFront.people.available(with: []) == .never)
    }
}
