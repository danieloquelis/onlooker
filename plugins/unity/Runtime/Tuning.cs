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

        // The extra view's target: 24-bit depth, 4x MSAA (spike 1).
        public const int DepthBits = 24;
        public const int Msaa = 4;

        // How long the room anchor may take to localize before the package
        // goes on without it (spike 5's 10 s).
        public const double AnchorTimeout = 10.0;

        // How often the session's state is logged.
        public const double ReportInterval = 1.0;

        // The bench's time on each stage of the phone's view (spike 5's 10 s).
        public const float BenchPhase = 10f;
    }
}
