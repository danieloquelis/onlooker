import Darwin

/// How much stack the calling thread has left, in bytes. A measurement for
/// the log (DESIGN.md, "Traps already paid for", iPhone), not a guard.
public enum StackRoom {
    public static func left() -> Int {
        let thread = pthread_self()
        // The stack's highest address; it grows down from there.
        let top = Int(bitPattern: pthread_get_stackaddr_np(thread))
        let size = pthread_get_stacksize_np(thread)
        var here = 0
        let position = withUnsafeMutablePointer(to: &here) { Int(bitPattern: $0) }
        return position - (top - size)
    }
}
