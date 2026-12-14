#if os(iOS)
import AVFoundation
#endif

/// The app's sound session, of which iOS gives each app one. While the
/// microphone listens it is set for recording (`PhoneMicrophone`); otherwise
/// for playing, so a video opened in the library is heard with the phone's
/// silent switch on (it was not, 2026-12-14).
public enum SoundSession {
    public static func forPlayback() {
        #if os(iOS)
        try? AVAudioSession.sharedInstance().setCategory(.playback, mode: .moviePlayback)
        #endif
    }
}
