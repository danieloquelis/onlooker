// An experiment in the test app, not product code: can the app's sound be
// taken where it leaves Unity, with nothing added to the scene by hand, and
// what does it look like there? (DESIGN.md, "Sound".)
//
//   am start -n <package>/<activity> --es onlooker_audio_probe on
//
// With that start option the probe finds the scene's AudioListener, adds a
// tap to its object (a script with OnAudioFilterRead: Unity then hands it
// every block of the listener's mix, on the audio thread), and plays a short
// tone once a second at a time it chose on the audio clock. Once a second it
// logs a line that begins AUDIOPROBE:
//
//   blocks, frames, channels   what the tap was handed
//   rate, buffer               what Unity says its output is
//   rms, peak                  how loud the mix was
//   gap                        the least and the most time between two blocks
//   drift                      audio clock minus the system clock since the start
//   tone                       where the tone began, by the block's time and
//                              the sample it was found at, minus when it was
//                              scheduled: says what a block's time means
//
// Meta's own mixed reality capture takes the sound the same way
// (OVRExternalComposition.cs, OVRMRAudioFilter).

using System.Collections;
using System.Diagnostics;
using UnityEngine;

public class TestAppAudioProbe : MonoBehaviour
{
    /// The tone: 1 kHz for a tenth of a second, a quarter of full scale.
    /// Loud enough to find, and nothing else in the scene sounds like it.
    const float ToneHz = 1000f, ToneSeconds = 0.1f, ToneLevel = 0.25f;
    /// A sample this far from zero, after quiet, is the tone beginning.
    const float ToneFound = 0.05f;

    [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.AfterSceneLoad)]
    static void Begin()
    {
        if (StartOption("onlooker_audio_probe") == null) return;
        var host = new GameObject("Audio probe");
        DontDestroyOnLoad(host);
        host.AddComponent<TestAppAudioProbe>();
    }

    Tap tap;
    AudioSource source;
    double nextTone;

    IEnumerator Start()
    {
        AudioListener listener = null;
        while (listener == null)
        {
            foreach (var l in FindObjectsByType<AudioListener>(FindObjectsSortMode.None))
                if (l.isActiveAndEnabled) listener = l;
            if (listener == null) yield return null;
        }
        tap = listener.gameObject.AddComponent<Tap>();
        var config = AudioSettings.GetConfiguration();
        AudioSettings.GetDSPBufferSize(out int buffer, out int buffers);
        UnityEngine.Debug.Log($"AUDIOPROBE listener on '{listener.gameObject.name}', rate {AudioSettings.outputSampleRate}, " +
                              $"buffer {buffer} x {buffers}, speakers {config.speakerMode}, driver rate {config.sampleRate}");

        int rate = AudioSettings.outputSampleRate;
        var samples = new float[(int)(rate * ToneSeconds)];
        for (int i = 0; i < samples.Length; i++) samples[i] = ToneLevel * Mathf.Sin(2 * Mathf.PI * ToneHz * i / rate);
        var clip = AudioClip.Create("probe tone", samples.Length, 1, rate, false);
        clip.SetData(samples, 0);
        source = gameObject.AddComponent<AudioSource>();
        source.clip = clip;
        source.spatialBlend = 0f;
        source.playOnAwake = false;

        nextTone = System.Math.Ceiling(AudioSettings.dspTime) + 1;
        while (true)
        {
            // One tone a second, on a whole second of the audio clock.
            source.PlayScheduled(nextTone);
            tap.Expect(nextTone);
            while (AudioSettings.dspTime < nextTone + 0.5) yield return null;
            UnityEngine.Debug.Log(tap.Report());
            nextTone += 1;
        }
    }

    /// Sits on the listener's object. Unity calls OnAudioFilterRead on the
    /// audio thread with each block of the listener's mix.
    class Tap : MonoBehaviour
    {
        readonly object gate = new object();
        int rate;
        long blocks, frames;
        int channels;
        double sumSquares;
        float peak;
        long lastTicks, firstTicks;
        double firstDsp, gapLeast = double.MaxValue, gapMost, drift;
        double expected = -1, toneOff = double.NaN;
        bool quiet = true, started;

        void Awake() { rate = AudioSettings.outputSampleRate; }

        public void Expect(double dsp) { lock (gate) { expected = dsp; toneOff = double.NaN; } }

        void OnAudioFilterRead(float[] data, int channelCount)
        {
            long now = Stopwatch.GetTimestamp();
            double dsp = AudioSettings.dspTime;
            lock (gate)
            {
                if (!started) { started = true; firstTicks = now; firstDsp = dsp; }
                else
                {
                    double gap = (now - lastTicks) / (double)Stopwatch.Frequency;
                    if (gap < gapLeast) gapLeast = gap;
                    if (gap > gapMost) gapMost = gap;
                }
                lastTicks = now;
                drift = (dsp - firstDsp) - (now - firstTicks) / (double)Stopwatch.Frequency;
                blocks++;
                channels = channelCount;
                int count = data.Length / channelCount;
                frames += count;
                bool loud = false;
                for (int i = 0; i < count; i++)
                {
                    float x = data[i * channelCount];
                    sumSquares += x * x;
                    float size = x < 0 ? -x : x;
                    if (size > peak) peak = size;
                    if (size > ToneFound)
                    {
                        if (quiet && double.IsNaN(toneOff) && expected > 0) toneOff = dsp + i / (double)rate - expected;
                        loud = true;
                    }
                }
                quiet = !loud;
            }
        }

        public string Report()
        {
            lock (gate)
            {
                string line = $"AUDIOPROBE blocks {blocks}, frames {frames}, channels {channels}, " +
                              $"rms {System.Math.Sqrt(sumSquares / System.Math.Max(1, frames)):F4}, peak {peak:F3}, " +
                              $"gap {gapLeast * 1000:F1} to {gapMost * 1000:F1} ms, drift {drift * 1000:F2} ms, " +
                              $"tone {(double.IsNaN(toneOff) ? "not found" : $"{toneOff * 1000:F2} ms")}";
                blocks = 0; frames = 0; sumSquares = 0; peak = 0; gapLeast = double.MaxValue; gapMost = 0;
                return line;
            }
        }
    }

    static string StartOption(string key)
    {
#if UNITY_ANDROID && !UNITY_EDITOR
        try
        {
            using var player = new AndroidJavaClass("com.unity3d.player.UnityPlayer");
            using var activity = player.GetStatic<AndroidJavaObject>("currentActivity");
            using var intent = activity.Call<AndroidJavaObject>("getIntent");
            string value = intent.Call<string>("getStringExtra", key);
            return string.IsNullOrEmpty(value) ? null : value;
        }
        catch (System.Exception) { }
#endif
        return null;
    }
}
