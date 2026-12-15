// What the package costs the app. Started with the test run's start options
// and one more:
//   am start ... --es onlooker_debug <address> --es onlooker_bench on
// it runs through four stages of the phone's view, over and over, for
// Tuning.BenchPhase seconds each: off, rendered only, rendered and read back
// but not encoded, and rendered, encoded and sent. For each it logs the app's frame times and the view's counters.
// The system's own once-a-second line (tag VrApi) has the late frames, GPU and
// CPU use for the same seconds; plugins/unity/TestApp~/bench.py puts the two
// together into the table in DESIGN.md ("What it does each frame").
//
// The view is drawn from the wearer's head, so both views draw the same
// content. The load to draw is the app's business (the test app's own start
// option), not the package's.

using System.Collections.Generic;
using UnityEngine;

namespace Onlooker
{
    internal sealed class Bench
    {
        readonly List<float> frameMs = new List<float>();
        ExtraView view;
        float phaseStart;
        long rendered, readBack, submitted, lost, refused, bytes;

        public void Update(ExtraView v)
        {
            if (v == null) return;
            float now = Time.unscaledTime;
            if (view != v)
            {
                view = v;
                view.BenchPose = () =>
                {
                    var head = Camera.main != null ? Camera.main.transform : null;
                    return head != null ? new Pose(head.position, head.rotation) : Pose.identity;
                };
                Begin(ViewStage.Off, now);
                return;
            }
            frameMs.Add(Time.unscaledDeltaTime * 1000f);
            if (now - phaseStart < Tuning.BenchPhase) return;
            End(now);
            Begin((ViewStage)(((int)view.Stage + 1) % 4), now);
        }

        void Begin(ViewStage stage, float now)
        {
            view.Stage = stage;
            phaseStart = now;
            frameMs.Clear();
            rendered = view.Rendered;
            readBack = view.ReadBack;
            lost = view.Lost;
            submitted = view.Submitted;
            refused = view.Refused;
            bytes = view.SentBytes;
            Log.Info($"bench stage {stage}");
        }

        void End(float now)
        {
            float seconds = now - phaseStart;
            int n = frameMs.Count;
            if (n == 0) return;
            frameMs.Sort();
            float sum = 0f;
            foreach (float ms in frameMs) sum += ms;
            float At(float p) => frameMs[Mathf.Min(n - 1, (int)(n * p))];
            Log.Info($"bench result stage={view.Stage} seconds={seconds:F1} frames={n} fps={1000f * n / sum:F1} " +
                     $"p50={At(0.5f):F2} p95={At(0.95f):F2} p99={At(0.99f):F2} max={frameMs[n - 1]:F2} " +
                     $"rendered={(view.Rendered - rendered) / seconds:F1} readback={(view.ReadBack - readBack) / seconds:F1} encoded={(view.Submitted - submitted) / seconds:F1} " +
                     $"lost={view.Lost - lost} refused={view.Refused - refused} " +
                     $"kbits={(view.SentBytes - bytes) * 8 / 1000 / seconds:F0}");
        }
    }
}
