// The app's sound, for the phone's recording (DESIGN.md, "Sound").
//
// The session puts this on the object that holds the scene's AudioListener
// while a phone is paired. Unity then hands it every block of the listener's
// mix, the sound as the wearer hears it, on its audio thread. The block goes
// to the core's link as it is; the link works out its time and sends it
// (onlooker_headset_link_send_sound). The time is the moment the wearer
// hears the block, so the link is also told how long Unity and the headset
// take to play it (HeardAfter). Nothing here changes the sound.
//
// It hears Unity's own audio only: an app that plays through FMOD or Wwise
// goes round it.

using System;
using UnityEngine;

namespace Onlooker
{
    [AddComponentMenu("")]
    internal sealed unsafe class SoundTap : MonoBehaviour
    {
        // Held while a block is handed to the link, and by the session while
        // it sets or destroys the link, so the audio thread never uses a link
        // that is gone.
        static readonly object Gate = new object();
        static IntPtr link;
        // Samples a second, read on the main thread: the audio thread may
        // ask Unity for little more than its clock.
        static volatile int rate;

        /// The listener it sits beside; the session looks for another when
        /// this one is switched off or gone.
        internal AudioListener Listener;

        internal static void SendTo(IntPtr to)
        {
            lock (Gate) link = to;
        }

        /// How long after Unity is handed a sample the wearer hears it, in
        /// seconds: the blocks Unity holds ahead of the system, as its
        /// settings say now, and the system's and the speakers' part. Main
        /// thread only.
        internal static double HeardAfter()
        {
            AudioSettings.GetDSPBufferSize(out int length, out int blocks);
            int samplesASecond = AudioSettings.outputSampleRate;
            double held = samplesASecond > 0 ? length * (double)blocks / samplesASecond : 0;
            return held + Tuning.SoundSystemDelay;
        }

        /// Tells the link when its sound is heard. Main thread only.
        internal static void TellDelay()
        {
            lock (Gate)
                if (link != IntPtr.Zero) Native.onlooker_headset_link_set_sound_delay(link, HeardAfter());
        }

        void OnEnable()
        {
            rate = AudioSettings.outputSampleRate;
            TellDelay();
            AudioSettings.OnAudioConfigurationChanged += OnConfigurationChanged;
        }

        void OnDisable()
        {
            AudioSettings.OnAudioConfigurationChanged -= OnConfigurationChanged;
        }

        void OnConfigurationChanged(bool deviceChanged)
        {
            rate = AudioSettings.outputSampleRate;
            TellDelay();
        }

        void OnAudioFilterRead(float[] data, int channels)
        {
            // Both clocks first: waiting for the gate must not make the block look late.
            double now = Session.Now, sampleTime = AudioSettings.dspTime;
            int samplesASecond = rate;
            if (channels < 1 || samplesASecond < 1 || data.Length < channels) return;
            lock (Gate)
            {
                if (link == IntPtr.Zero) return;
                fixed (float* samples = data)
                    Native.onlooker_headset_link_send_sound(link, now, sampleTime, samplesASecond, channels, samples,
                                                            (UIntPtr)(data.Length / channels));
            }
        }
    }
}
