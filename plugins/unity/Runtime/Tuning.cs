// Every number the package uses, with where it came from. The settings page
// (DESIGN.md, "Settings") will make the first four changeable; until then
// these are the values spike 5 measured (spikes/FINDINGS.md, spike 5).

namespace Onlooker
{
    internal static class Tuning
    {
        // The picture. Width is a setting; the height follows from the shape of
        // the phone's camera image, which is not (DESIGN.md, "What it does each
        // frame"). 1440 at 30 a second, HEVC at 12 Mbit/s: spike 5's table.
        public const int Width = 1440;
        public const int Fps = 30;
        public const int Bitrate = 12_000_000;
        public const Codec VideoCodec = Codec.Hevc;

        // Readback: a pool of four buffers, and no new frame while two
        // readbacks are outstanding (spike 5).
        public const int ReadbackBuffers = 4;
        public const int MaxReadbacks = 2;

        // How often the session looks for the scene's listener when its tap
        // has none (seconds). Chosen, not measured: a scene change leaves at
        // most this much sound out.
        public const double SoundCheckInterval = 1.0;

        // From Unity handing a sample to the system until the Quest 3's
        // speakers play it, in seconds, on top of what Unity itself holds
        // ahead (which is asked for: SoundTap.HeardAfter). Measured
        // 2026-12-14, one take, 5 sounds: the phone's microphone heard each
        // 99.6 to 100.1 ms after the moment Unity was handed it. Less
        // Unity's 85.3 ms (4 blocks of 512 at 24,000 a second), the phone's
        // 2.4 ms input latency and about 3 ms through the air (the phone
        // about a metre away; the distance was not measured): 9 ms, good to
        // a few. Another headset has another number (DESIGN.md, "Sound").
        public const double SoundSystemDelay = 0.009;

        // The extra view's target: 24-bit depth, 4x MSAA (spike 1).
        public const int DepthBits = 24;
        public const int Msaa = 4;

        // The moment a frame is drawn for, when the runtime does not give
        // it: how far ahead of the end of the frame's drawing it lies, and
        // the frames a second. On a Quest 3 at 72 frames a second a tracked
        // hand's pose is for a moment 21.0 ms after the frame's drawing ends
        // (median of 1122 frames, 18.4 to 24.2 ms; desk run, 2026-12-13). A
        // lead outside the two limits is taken as no answer (a frame is
        // never shown before it is drawn, nor a fifth of a second after).
        public const double DisplayLead = 0.021;
        public const double MinDisplayLead = 0.0;
        public const double MaxDisplayLead = 0.2;
        public const float DisplayHz = 72f;
        // How fast the gap between the hand's time and the head's follows
        // what is seen: a tenth of the way each picture with a hand in
        // view, so in a third of a second. Chosen.
        public const double HandGapBlend = 0.1;

        // How long the room anchor may take to localize before the package
        // goes on without it (spike 5's 10 s).
        public const double AnchorTimeout = 10.0;

        // How often the session's state is logged.
        public const double ReportInterval = 1.0;

        // The bench's time on each stage of the phone's view (spike 5's 10 s).
        public const float BenchPhase = 10f;
    }
}
