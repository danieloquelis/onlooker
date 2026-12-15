// The moment the app's frame now being built is drawn for. Part of the
// Quest adapter: it asks Meta's runtime (DESIGN.md, "The Quest adapter").
//
// The app draws its tracked things, the hands above all, where the headset
// expects them to be when the frame is shown, not where they are when it is
// drawn. That moment is what a picture of the phone's view has to carry, so
// the phone can lay it over the camera image of the same moment (DESIGN.md,
// "How one frame travels").
//
// The runtime states it twice, and the two differ. The head's render pose
// carries a time, every frame. A tracked hand's state carries the time its
// pose was asked for. On a Quest 3 at 72 frames a second the hand's is one
// frame later than the head's: 13.88 ms, median of 1122 frames, 12.2 to
// 15.5 ms (measured on the desk). The hands are what a viewer checks
// against the camera image, so the hand's time is the frame's moment. With
// no hand in view, it is the head's time plus the gap last seen between
// the two.

using UnityEngine;

namespace Onlooker
{
    internal static class FrameClock
    {
        // The head's time for the frame last asked about, in the runtime's
        // clock, and the hand's time minus the head's, in seconds. The gap
        // is one frame until a hand has been seen (as measured, above).
        static double headTime;
        static double gap = -1;

        // Seconds from now to the moment the frame being built is drawn
        // for. False if the runtime does not say or says something no
        // display does; `seconds` is then the value measured on a Quest 3.
        public static bool Lead(out double seconds)
        {
            headTime = OVRPlugin.GetNodePoseStateRaw(OVRPlugin.Node.Head, OVRPlugin.Step.Render).Time;
            double now = OVRPlugin.GetTimeInSeconds();
            if (gap < 0) gap = Period;
            seconds = headTime + gap - now;
            if (headTime > 0 && now > 0 && seconds >= Tuning.MinDisplayLead && seconds <= Tuning.MaxDisplayLead) return true;
            headTime = 0;
            seconds = Tuning.DisplayLead;
            return false;
        }

        // Tells the clock the time a tracked hand's pose was asked for in
        // this frame, in the runtime's clock. The gap follows it slowly:
        // the two times each waver by a millisecond or two.
        public static void HandDrawnFor(double time)
        {
            if (headTime <= 0 || gap < 0) return;
            double seen = time - headTime;
            if (seen < Tuning.MinDisplayLead || seen > Tuning.MaxDisplayLead) return;
            gap += (seen - gap) * Tuning.HandGapBlend;
        }

        // The hand's time minus the head's, as last known, in seconds.
        public static double HandGap => gap < 0 ? Period : gap;

        // Seconds from one of the app's frames to the next.
        public static double Period
        {
            get
            {
                float hz = OVRPlugin.systemDisplayFrequency;
                if (hz <= 0f) hz = (float)Screen.currentResolution.refreshRateRatio.value;
                return hz > 0f ? 1.0 / hz : 1.0 / Tuning.DisplayHz;
            }
        }
    }
}
