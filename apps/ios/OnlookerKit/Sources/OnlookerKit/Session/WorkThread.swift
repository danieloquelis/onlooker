import Foundation

/// A serial thread of our own, with a big stack, so the session's work
/// never runs on ARKit's delegate queue and never depends on how much stack
/// a dispatch thread has (544 KB). 8 MB is chosen, not measured: Core Image
/// was once blamed for running out of stack, wrongly (FrameHandler), and
/// what it really needs is not known.
public final class WorkThread: @unchecked Sendable {
    public static let stackSize = 8 << 20

    private let condition = NSCondition()
    private var jobs: [@Sendable () -> Void] = []
    private var stopped = false

    public init(name: String) {
        let thread = Thread { [self] in loop() }
        thread.name = name
        thread.stackSize = Self.stackSize
        thread.qualityOfService = .userInteractive
        thread.start()
    }

    /// Queues `job`, however many are waiting.
    public func run(_ job: @escaping @Sendable () -> Void) {
        condition.lock()
        defer { condition.unlock() }
        guard !stopped else { return }
        jobs.append(job)
        condition.signal()
    }

    /// Queues `job` only if fewer than `limit` jobs are waiting; says whether
    /// it did.
    public func tryRun(limit: Int, _ job: @escaping @Sendable () -> Void) -> Bool {
        condition.lock()
        defer { condition.unlock() }
        guard !stopped, jobs.count < limit else { return false }
        jobs.append(job)
        condition.signal()
        return true
    }

    /// Ends the thread once the job running now, if any, returns. Jobs still
    /// waiting are dropped.
    public func stop() {
        condition.lock()
        stopped = true
        jobs.removeAll()
        condition.signal()
        condition.unlock()
    }

    private func loop() {
        while true {
            condition.lock()
            while !stopped && jobs.isEmpty { condition.wait() }
            if stopped { condition.unlock(); return }
            let job = jobs.removeFirst()
            condition.unlock()
            autoreleasepool { job() }
        }
    }
}
