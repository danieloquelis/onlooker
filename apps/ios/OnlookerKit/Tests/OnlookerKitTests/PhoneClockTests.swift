import Foundation
import Testing
@testable import OnlookerKit

struct PhoneClockTests {
    /// The clock follows the date, so the app's next run starts ahead of
    /// this one: a headset left running holds times from the run before,
    /// and draws no picture for a time before them (PROTOCOL.md, `pt`).
    @Test func followsTheDate() {
        #expect(abs(PhoneClock.now - Date().timeIntervalSinceReferenceDate) < 1)
    }

    /// Camera frames and the microphone are stamped with the system's
    /// uptime. Their times land on the clock, and keep their spacing.
    @Test func uptimeStampsLandOnTheClock() {
        let uptime = ProcessInfo.processInfo.systemUptime
        #expect(abs(PhoneClock.fromUptime(uptime) - PhoneClock.now) < 0.01)
        let frame = 1.0 / 60
        #expect(abs(PhoneClock.fromUptime(uptime + frame) - PhoneClock.fromUptime(uptime) - frame) < 1e-6)
    }
}
