// QR readings on the Quest, from MR Utility Kit. The Core SDK's own route is
// obsolete since SDK 210 ("The QR Code Detection API has moved to MRUK"), so
// MR Utility Kit it is (DESIGN.md, "Not proven", item 2).
//
// MR Utility Kit allows one instance; a second destroys itself. So:
// - If the app has one, borrow it: switch QR tracking on in its settings and
//   put the app's setting back when done.
// - If not, add one, set before it wakes: no room loaded from the device and
//   no world locking. World locking is on by default and moves the camera
//   rig's tracking space, which is the app's business, not ours.
//
// Known gap: if the app loads a later scene with an MR Utility Kit of its own
// while ours exists, the app's is the one destroyed. Not solved yet.

using System.Collections.Generic;
using Meta.XR.MRUtilityKit;
using UnityEngine;

namespace Onlooker
{
    internal sealed class QrSource
    {
        MRUK own;
        MRUK borrowed;
        OVRAnchor.TrackerConfiguration appSetting;
        readonly List<MRUKTrackable> trackables = new List<MRUKTrackable>();

        public bool Borrowing => borrowed != null;

        public void Start()
        {
            if (MRUK.Instance != null)
            {
                Borrow(MRUK.Instance);
                return;
            }
            var go = new GameObject("Onlooker QR");
            go.SetActive(false);   // so MRUK's Awake runs only once it is set up
            go.hideFlags = HideFlags.HideInHierarchy;
            Object.DontDestroyOnLoad(go);
            own = go.AddComponent<MRUK>();
            own.SceneSettings ??= new MRUK.MRUKSettings();
            own.SceneSettings.LoadSceneOnStartup = false;
            own.SceneSettings.TrackerConfiguration = new OVRAnchor.TrackerConfiguration { QRCodeTrackingEnabled = true };
            own.EnableWorldLock = false;
            go.SetActive(true);
            Log.Info("QR codes: MR Utility Kit added (room loading and world locking off)");
        }

        void Borrow(MRUK app)
        {
            borrowed = app;
            appSetting = app.SceneSettings.TrackerConfiguration;
            var c = appSetting;
            c.QRCodeTrackingEnabled = true;
            app.SceneSettings.TrackerConfiguration = c;
            Log.Info($"QR codes: the app's MR Utility Kit, QR tracking switched on (it was {(appSetting.QRCodeTrackingEnabled ? "on" : "off")})");
        }

        // The app's MR Utility Kit can come and go with its scenes: take up a
        // new one, and keep QR tracking on in it.
        public void Update()
        {
            var current = MRUK.Instance;
            if (current == null || current == own || current == borrowed) return;
            borrowed = null;
            Borrow(current);
        }

        public void Stop()
        {
            if (borrowed != null)
            {
                borrowed.SceneSettings.TrackerConfiguration = appSetting;
                borrowed = null;
            }
            if (own != null)
            {
                Object.Destroy(own.gameObject);
                own = null;
            }
        }

        public delegate void Reading(MRUKTrackable code, string payload);

        // Every QR code tracked now. MR Utility Kit updates their poses about
        // twice a second (spike 2), so a caller that wants new readings only
        // compares with what it saw last.
        public void ForEach(Reading each)
        {
            var mruk = MRUK.Instance;
            if (mruk == null) return;
            mruk.GetTrackables(trackables);
            foreach (var t in trackables)
            {
                if (t == null || t.TrackableType != OVRAnchor.TrackableType.QRCode) continue;
                each(t, t.MarkerPayloadString);
            }
        }
    }
}
