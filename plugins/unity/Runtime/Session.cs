// The package's one object. Starts itself after the first scene loads: no
// prefab, no component for the app to add (DESIGN.md, "Unity package").
//
// What it does, in order:
// 1. Watches for the phone's pairing QR (QrSource).
// 2. On seeing it, opens the link to the phone and, once the head is
//    tracked, puts a room anchor on the floor under the head: from then on,
//    everything given to the core is relative to that anchor.
// 3. Every frame: feeds the phone's messages and the QR readings to the
//    core's aligner, which finds where the phone is in the headset's space.
// 4. Once the phone has sent its lens, renders the phone's view, one picture
//    for each camera image the phone keeps, and sends it as video (ExtraView).
// 5. Keeps the pairing at each lock: the core's record and the saved room
//    anchor (Keep). An app started again loads both and calls the phone
//    without a scan (PROTOCOL.md, "Keeping a pairing").
//
// For a test with nobody in the headset, the app can be started with
//   adb shell am start -n <package>/<activity> --es onlooker_debug <address>
// It then connects at once to a stand-in phone at that address
// (core/tools/fake_phone.cpp) with its default key and a made-up alignment,
// asks for no permission, reads no QR code and keeps nothing.

using System;
using System.Collections.Generic;
using Stopwatch = System.Diagnostics.Stopwatch;
using System.Runtime.InteropServices;
using System.Text;
using Meta.XR.MRUtilityKit;
using UnityEngine;
using UnityEngine.Android;

namespace Onlooker
{
    [DefaultExecutionOrder(10000)]   // after the app's own Updates have moved the head
    internal sealed unsafe class Session : MonoBehaviour
    {
        const string PairPrefix = "onlooker://pair";
        // The stand-ins' key (ONLOOKER_STAND_IN_KEY in the core's header).
        const string StandInKey = "standinstandin00";
        const string ScenePermission = "com.oculus.permission.USE_SCENE";

        static readonly Stopwatch Clock = Stopwatch.StartNew();
        /// The package's clock. Read from the audio thread too (SoundTap).
        internal static double Now => Clock.Elapsed.TotalSeconds;

        // ------------------------------------------------------------- start

        [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.AfterSceneLoad)]
        [UnityEngine.Scripting.Preserve]
        static void Boot()
        {
#if UNITY_ANDROID && !UNITY_EDITOR
            if (!Debug.isDebugBuild)
            {
                // Release builds leave it out (DESIGN.md, "In someone else's app").
                return;
            }
            var go = new GameObject("Onlooker") { hideFlags = HideFlags.HideInHierarchy };
            DontDestroyOnLoad(go);
            go.AddComponent<Session>();
#endif
        }

        readonly QrSource qr = new QrSource();
        readonly Dictionary<MRUKTrackable, (Vector3 position, Quaternion rotation)> lastSeen =
            new Dictionary<MRUKTrackable, (Vector3, Quaternion)>();

        string debugHost;
        bool broken;
        SoundTap tap;
        double nextSoundCheck;
        IntPtr link, aligner, motion;
        string pairedTo;   // host:port of the phone the link goes to
        string pairedCode; // that and the code's key: a new key is a new start
        PairInfo pairInfo; // the code itself, for the kept record
        float qrSize;
        Transform room;
        OVRSpatialAnchor roomAnchor;
        double anchorStarted;
        bool roomReady;
        bool roomLoading;  // a kept anchor is being loaded
        Guid keptRoom;     // the saved anchor's id; empty until saved
        int generation;    // goes up at each Unpair: work begun before is stale
        bool wasLost, toldOld;
        bool paused;       // the system paused the app: nothing is drawn
        float[] intr;
        ExtraView view;
        Coroutine rendering;
        float headTurn, headTravel;
        double nextReport;
        int readings, refusedReadings;
        Bench bench;
        TakeLog take;
        OVRCameraRig rig;
        double shotDisplay;   // headset clock: the display time of the frame the last picture was drawn in
        double lead;          // seconds from the last frame asked about to its display time
        bool leadFromSystem;
        bool forceDistances;
        OVRPlugin.HandState handState;

        void Start()
        {
            if (!CheckNative()) return;
            debugHost = StartOption("onlooker_debug");
            if (debugHost != null)
            {
                Log.Info($"test run: straight to the stand-in phone at {debugHost}");
                Pair($"{PairPrefix}?h={debugHost}&p=47800&k={StandInKey}&s=50");
                float* offset = stackalloc float[3] { 0f, 0f, 0f };
                Native.onlooker_aligner_force(aligner, 0f, 1f, offset, Now);
                if (StartOption("onlooker_bench") != null)
                {
                    Log.Info($"bench: {Tuning.BenchPhase:F0} s for each stage of the phone's view");
                    bench = new Bench();
                }
                return;
            }
            // The Spatial Data permission is the wearer's to give (DESIGN.md,
            // "In someone else's app"). Without it there are no QR readings.
            if (!Permission.HasUserAuthorizedPermission(ScenePermission))
                Permission.RequestUserPermission(ScenePermission);
            qr.Start();
            if (Keep.TryLoad(out var anchor, out var record)) Resume(anchor, record);
        }

        // The native library is there, and its structures are the size this
        // code thinks they are. If not, the package switches itself off rather
        // than read the wrong bytes.
        bool CheckNative()
        {
            try
            {
                Log.Info("core " + Marshal.PtrToStringAnsi(Native.onlooker_version()));
            }
            catch (Exception e)
            {
                Log.Error("the core library is missing; switched off. " + e.Message);
                broken = true;
                return false;
            }
            var sizes = new (string name, int have, int want)[]
            {
                ("pair info", sizeof(PairInfo), 104), ("message", sizeof(Message), 256),
                ("link state", sizeof(HeadsetLinkState), 232), ("wearer", sizeof(Wearer), 24),
                ("pairing record", sizeof(PairingRecord), 156),
                ("encoder settings", sizeof(EncoderSettings), 24),
                ("encoder info", sizeof(EncoderInfo), 184), ("tracker profile", sizeof(TrackerProfile), 72),
                ("QR reading", sizeof(QrReading), 64), ("aligner event", sizeof(AlignerEvent), 120),
                ("aligner state", sizeof(AlignerState), 168), ("picture", sizeof(Picture), 48),
            };
            foreach (var (name, have, want) in sizes)
            {
                if (have == want) continue;
                Log.Error($"the {name} is {have} bytes here and {want} in the core; switched off");
                broken = true;
            }
            return !broken;
        }

        // ------------------------------------------------------------ pairing

        void Pair(string url)
        {
            PairInfo info;
            var bytes = Encoding.UTF8.GetBytes(url + "\0");
            fixed (byte* u = bytes)
                if (Native.onlooker_pair_url_parse(u, &info) != Status.Ok) return;
            string host = Native.Text(info.host, 64);
            string to = $"{host}:{info.port}";
            // The phone's app makes a new key each time it starts. A code with
            // a new key is a fresh start of the phone's side, even from the
            // same address: the old link would wait for poses that never come
            // (the restarted app knows no headset until it hears a hello).
            string code = $"{to} {Native.Text(info.key, 32)}";
            if (code == pairedCode) return;

            // Another phone, a new code, or the first: start again from nothing.
            if (link != IntPtr.Zero)
                Log.Info(to == pairedTo ? "the phone shows a new code; pairing again from the start"
                                        : $"a different phone ({to}); pairing again from the start");
            Forget(true);
            Unpair();
            Open(info, false);
        }

        // A pairing kept from before the app started again: the link without
        // a reset, the alignment as it was, and the room anchor it is in.
        void Resume(Guid anchor, string text)
        {
            PairingRecord record;
            var bytes = Encoding.UTF8.GetBytes(text);
            Status read;
            fixed (byte* t = bytes) read = Native.onlooker_pairing_record_read(t, (UIntPtr)bytes.Length, &record);
            if (read != Status.Ok)
            {
                Log.Warning("the kept pairing cannot be read; waiting for the code");
                Keep.Delete();
                return;
            }
            PairInfo info = record.pair;
            if (!Open(info, true)) return;
            Native.onlooker_aligner_restore(aligner, &record, Now);
            Log.Info($"coming back to the kept pairing with {pairedTo}, world {Native.Text(record.world, 17)}, " +
                     $"heading {record.heading_degrees:F2} degrees");
            take?.Room(Now, "kept");
            LoadRoom(anchor);
        }

        bool Open(PairInfo info, bool resumed)
        {
            string host = Native.Text(info.host, 64);
            string to = $"{host}:{info.port}";
            var message = new byte[256];
            IntPtr made;
            Status status;
            fixed (byte* m = message)
                status = resumed ? Native.onlooker_headset_link_create_resumed(&info, 0, Now, IntPtr.Zero, &made, m, (UIntPtr)message.Length)
                                 : Native.onlooker_headset_link_create(&info, 0, Now, IntPtr.Zero, &made, m, (UIntPtr)message.Length);
            if (status != Status.Ok)
            {
                fixed (byte* m = message) Log.Error($"cannot reach the phone at {to}: {Native.Text(m, message.Length)}");
                return false;
            }
            link = made;
            SoundTap.SendTo(link);
            SoundTap.TellDelay();
            TellDrawing();
            pairedTo = to;
            pairedCode = $"{to} {Native.Text(info.key, 32)}";
            pairInfo = info;
            qrSize = info.size_mm;
            take ??= TakeLog.Open();
            take?.Pair(Now, host, info.port, info.size_mm);

            TrackerProfile profile;
            Native.onlooker_tracker_profile_quest3(&profile);
            IntPtr a;
            Native.onlooker_aligner_create(&profile, &a);
            aligner = a;
            Native.onlooker_aligner_set_qr_size(aligner, qrSize);
            IntPtr hm;
            Native.onlooker_head_motion_create(&hm);
            motion = hm;
            Log.Info($"{(resumed ? "calling" : "pairing with")} the phone at {to}, code {qrSize:F0} mm");
            return true;
        }

        // The kept pairing is dropped, and its anchor with it. `tell`: the
        // phone is told, so that it drops its record too and shows its code
        // (PROTOCOL.md, "Ending"); not when the phone is the one that said so.
        // Call it before Unpair, which closes the link.
        void Forget(bool tell)
        {
            if (tell && link != IntPtr.Zero) Native.onlooker_headset_link_send_bye(link, 1);
            Keep.Delete();
            if (keptRoom == Guid.Empty) return;
            var id = keptRoom;
            keptRoom = Guid.Empty;
            Keep.EraseAnchor(id);
        }

        // After each lock: the record and the anchor's id, so that the app
        // can come back. Not before the anchor is saved.
        void KeepPairing()
        {
            if (debugHost != null || aligner == IntPtr.Zero || keptRoom == Guid.Empty) return;
            PairingRecord record;
            PairInfo info = pairInfo;
            if (Native.onlooker_aligner_get_record(aligner, &info, &record) != Status.Ok) return;
            var buffer = new byte[1024];
            UIntPtr written;
            Status status;
            fixed (byte* b = buffer) status = Native.onlooker_pairing_record_write(&record, b, (UIntPtr)buffer.Length, &written);
            if (status != Status.Ok) return;
            Keep.Save(keptRoom, Encoding.UTF8.GetString(buffer, 0, (int)written));
            Log.Info("pairing kept: the app can come back to it without a scan");
        }

        void Unpair()
        {
            generation++;
            if (rendering != null) StopCoroutine(rendering);
            rendering = null;
            view?.Dispose();   // before the link: its thread sends on it
            view = null;
            intr = null;
            SoundTap.SendTo(IntPtr.Zero);   // before the link goes: the audio thread sends on it
            if (tap != null) Destroy(tap);
            tap = null;
            if (link != IntPtr.Zero) Native.onlooker_headset_link_destroy(link);
            if (aligner != IntPtr.Zero) Native.onlooker_aligner_destroy(aligner);
            if (motion != IntPtr.Zero) Native.onlooker_head_motion_destroy(motion);
            link = aligner = motion = IntPtr.Zero;
            pairedTo = null;
            pairedCode = null;
            if (room != null) Destroy(room.gameObject);
            room = null;
            roomReady = false;
            roomLoading = false;
            keptRoom = Guid.Empty;
            wasLost = toldOld = false;
        }

        // The headset's own coordinates move when the wearer recentres; a
        // spatial anchor does not. It goes on the floor under the head, and
        // only once the head is tracked: before that the head's pose is a
        // default, and an anchor made then lands somewhere else once tracking
        // starts. A stand-in run pairs on the app's first frame and shows
        // this (the phone's view from above and too far away); a real
        // pairing waits for a QR reading, so tracking is running.
        void MakeRoom()
        {
            if (room != null || roomLoading || !OVRPlugin.GetNodePositionTracked(OVRPlugin.Node.Head)) return;
            var head = Head();
            var at = head != null ? new Vector3(head.position.x, 0f, head.position.z) : Vector3.zero;
            var go = new GameObject("Onlooker Room") { hideFlags = HideFlags.HideInHierarchy };
            DontDestroyOnLoad(go);
            go.transform.SetPositionAndRotation(at, Quaternion.identity);
            room = go.transform;
            roomAnchor = go.AddComponent<OVRSpatialAnchor>();
            anchorStarted = Now;
            Log.Info($"room anchor made on the floor under the head, at ({at.x:F2}, {at.z:F2})");
            take?.Room(Now, "made");
        }

        void WatchRoom(double now)
        {
            if (room == null || roomReady) return;
            if (roomAnchor.Localized)
            {
                roomReady = true;
                Log.Info("room anchor in place");
                take?.Room(now, "anchored");
                if (debugHost == null) SaveRoom();
            }
            else if (now - anchorStarted > Tuning.AnchorTimeout)
            {
                // Without it the package still runs, but a recentre breaks the alignment.
                roomReady = true;
                Log.Warning("no room anchor: a recentre will break the alignment");
                take?.Room(now, "unanchored");
            }
        }

        // Saved, so that it outlives the app (measured: saved in 0.08 s).
        void SaveRoom()
        {
            int mine = generation;
            var anchor = roomAnchor;
            Keep.SaveAnchor(anchor, (saved, status) =>
            {
                if (mine != generation) return;
                if (!saved)
                {
                    Log.Warning($"the room anchor was not saved ({status}): a restart will need a scan");
                    return;
                }
                keptRoom = anchor.Uuid;
                KeepPairing();   // if the pairing locked before the anchor was saved
            });
        }

        // Measured on a Quest 3: back in 0.1 s, within 0.55 cm and 0.43
        // degrees.
        void LoadRoom(Guid id)
        {
            int mine = generation;
            roomLoading = true;
            double started = Now;
            Keep.LoadAnchor(id, (placed, unbound) =>
            {
                if (mine != generation) return;
                if (!placed)
                {
                    Log.Warning("the kept room anchor did not come back; waiting for the code");
                    Forget(true);
                    Unpair();
                    return;
                }
                var go = new GameObject("Onlooker Room") { hideFlags = HideFlags.HideInHierarchy };
                DontDestroyOnLoad(go);
                roomAnchor = go.AddComponent<OVRSpatialAnchor>();
                unbound.BindTo(roomAnchor);
                room = go.transform;
                keptRoom = id;
                roomLoading = false;
                roomReady = true;
                Log.Info($"kept room anchor back in {(Now - started) * 1000:F0} ms");
                take?.Room(Now, "anchored");
            });
        }

        static Transform Head() => Camera.main != null ? Camera.main.transform : null;

        // ------------------------------------------------------------- frames

        void Update()
        {
            if (broken) return;
            double now = Now;
            qr.Update();
            if (link != IntPtr.Zero) MakeRoom();
            WatchRoom(now);
            if (room != null) TrackHead(now);
            ReadQr(now);
            if (link == IntPtr.Zero) return;
            TellDrawing();
            TapSound(now);
            ReadPhone(now);
            if (!WatchLink()) return;
            Native.onlooker_aligner_update(aligner, now);
            TakeEvents();
            TellPairing();
            if (view == null && intr != null && roomReady) StartView();
            bench?.Update(view);
            if (now >= nextReport)
            {
                nextReport = now + Tuning.ReportInterval;
                Report();
            }
        }

        // The app's sound: a tap beside the scene's listener while a phone
        // is paired. Scenes change and listeners with them, so look again
        // now and then.
        void TapSound(double now)
        {
            if (now < nextSoundCheck) return;
            nextSoundCheck = now + Tuning.SoundCheckInterval;
            if (tap != null && tap.Listener != null && tap.Listener.isActiveAndEnabled) return;
            if (tap != null) Destroy(tap);
            tap = null;
            foreach (var listener in FindObjectsByType<AudioListener>(FindObjectsSortMode.None))
            {
                if (!listener.isActiveAndEnabled) continue;
                tap = listener.gameObject.AddComponent<SoundTap>();
                tap.hideFlags = HideFlags.HideInInspector | HideFlags.DontSave;
                tap.Listener = listener;
                Log.Info($"taking the app's sound at '{listener.gameObject.name}': {AudioSettings.outputSampleRate} samples a second, " +
                         $"heard {SoundTap.HeardAfter() * 1000:F1} ms after Unity has it");
                return;
            }
        }

        void TrackHead(double now)
        {
            var head = Head();
            if (head == null || motion == IntPtr.Zero) return;
            float* p = stackalloc float[3];
            float* q = stackalloc float[4];
            Space.ToCore(room, head.position, p);
            Space.ToCore(room, head.rotation, q);
            float turn, travel;
            Native.onlooker_head_motion_update(motion, now, p, q, &turn, &travel);
            headTurn = turn;
            headTravel = travel;
        }

        void ReadQr(double now)
        {
            if (debugHost != null) return;
            qr.ForEach((code, payload) =>
            {
                if (payload == null || !payload.StartsWith(PairPrefix, StringComparison.Ordinal)) return;
                var tf = code.transform;
                if (lastSeen.TryGetValue(code, out var last) && last.position == tf.position && last.rotation == tf.rotation) return;
                lastSeen[code] = (tf.position, tf.rotation);

                Pair(payload);
                if (aligner == IntPtr.Zero || !roomReady) return;
                if (!(code.PlaneRect is Rect rect) || float.IsNaN(rect.width)) return;

                var reading = new QrReading
                {
                    time = now,
                    width = rect.width,
                    head_turn = headTurn,
                    head_travel = headTravel,
                    has_rotation = 1,
                    has_capture_time = 0,   // MR Utility Kit does not say when
                };
                Space.ToCore(room, tf.TransformPoint(rect.center), reading.centre);
                Space.QrToCore(room, tf.rotation, reading.rotation);
                int outcome;
                Native.onlooker_aligner_add_qr(aligner, &reading, &outcome);
                take?.Qr(now, room.InverseTransformPoint(tf.TransformPoint(rect.center)),
                         Quaternion.Inverse(room.rotation) * tf.rotation, rect.width, headTurn, headTravel);
                readings++;
                if (outcome != (int)QrOutcome.Queued) refusedReadings++;
            });
        }

        void ReadPhone(double now)
        {
            Message m;
            double arrival;
            while (Native.onlooker_headset_link_next_message(link, now, &m, &arrival) == Status.Ok)
            {
                Native.onlooker_aligner_add_message(aligner, &m, arrival);
                take?.Message(m, arrival);
                if (m.type == (int)MessageType.Info && m.has_intr != 0 && intr == null)
                {
                    intr = new float[6];
                    for (int i = 0; i < 6; i++) intr[i] = m.intr[i];
                    Log.Info($"phone {Native.Text(m.model, 64)}: lens {intr[0]:F1} {intr[1]:F1} {intr[2]:F1} {intr[3]:F1}, " +
                             $"image {intr[4]:F0}x{intr[5]:F0}");
                }
            }
        }

        void TakeEvents()
        {
            AlignerEvent e;
            while (Native.onlooker_aligner_next_event(aligner, &e) == Status.Ok)
            {
                take?.Event(e);
                switch ((EventKind)e.kind)
                {
                    case EventKind.Lock:
                        Log.Info($"paired: heading {e.heading_degrees:F2} degrees from {(e.from == 2 ? "the code's orientation" : "positions")}, " +
                                 $"fit {e.error * 1000f:F1} mm, {e.used} readings");
                        KeepPairing();
                        break;
                    case EventKind.Repair:
                        Log.Info("the code is shown again: pairing again");
                        break;
                    case EventKind.Check:
                        if (e.arrival != 0)
                            Log.Info($"code seen again, {e.check_error * 1000f:F0} mm from where the alignment puts it, " +
                                     $"{e.distance:F2} m from where it was paired");
                        break;
                }
            }
        }

        // The phone shows where the pairing stands and closes its code when
        // pairing again has locked; and it goes by which of its worlds the
        // alignment was made in, never by "locked" alone (PROTOCOL.md,
        // `ping`). The link sends a ping only when this changes.
        void TellPairing()
        {
            AlignerState a;
            Native.onlooker_aligner_get_state(aligner, &a);
            int pairing = a.locked != 0 ? 2 : a.aligned != 0 ? 1 : 0;
            byte* world = stackalloc byte[Native.IdLength + 1];
            world[0] = 0;
            Native.onlooker_aligner_get_world(aligner, world, (UIntPtr)(Native.IdLength + 1));
            Native.onlooker_headset_link_set_pairing(link, pairing, a.pairings, world);
        }

        // Whether the app is drawing: not while the system has paused it,
        // and not while the headset is off the wearer's head. The link's
        // own thread goes on pinging then, so the phone is told (`dr`), and
        // shows that the headset is away instead of waiting for pictures.
        // Meta ("Application lifecycle handling"): a headset taken off
        // pauses the app only after the time set for Auto Sleep; until then
        // only its presence sensor says so.
        void TellDrawing()
        {
            if (link == IntPtr.Zero) return;
            Native.onlooker_headset_link_set_drawing(link, !paused && OVRPlugin.userPresent ? 1 : 0);
        }

        void OnApplicationPause(bool pause)
        {
            paused = pause;
            TellDrawing();
        }

        void StartView()
        {
            // A test may ask for the distances whatever the phone says:
            // `--es onlooker_depth on`.
            forceDistances = StartOption("onlooker_depth") == "on";
            view = new ExtraView(intr, link, Camera.main);
            view.FrameRendered += OnRendered;
            rendering = StartCoroutine(view.Render(NextShot, Sending));
        }

        // For the take log: each picture's times, the hands drawn in it and
        // the times the headset gives for them.
        void OnRendered(ExtraView.Shot shot)
        {
            // The hands' times also keep the frame clock right, log or no log.
            double now = Now, toOurs = now - OVRPlugin.GetTimeInSeconds();
            var left = HandTimes(OVRPlugin.Hand.HandLeft, toOurs);
            var right = HandTimes(OVRPlugin.Hand.HandRight, toOurs);
            if (take == null || room == null) return;
            HeadsetLinkState s;
            Native.onlooker_headset_link_get_state(link, &s);
            take.Frame(now, shot.Time, shot.Key, shot.PoseTime, shotDisplay, s.clock_offset, s.clock_known != 0,
                       Hand(OVRInput.Controller.LHand, OVRInput.Controller.LTouch), left,
                       Hand(OVRInput.Controller.RHand, OVRInput.Controller.RTouch), right);
        }

        // The two times the headset states for a hand's pose, in this
        // clock: the moment it was asked for, which the frame clock takes
        // as the frame's moment, and the moment its cameras saw the hand. Null when the hand is not
        // tracked. Meta: the pose an app gets is carried forward from the
        // second to the first ("Use Unextrapolated Hand Poses").
        (double requested, double sample)? HandTimes(OVRPlugin.Hand hand, double toOurs)
        {
            if (!OVRPlugin.GetHandState(OVRPlugin.Step.Render, hand, ref handState)) return null;
            if ((handState.Status & OVRPlugin.HandStatus.HandTracked) == 0) return null;
            FrameClock.HandDrawnFor(handState.RequestedTimeStamp);
            return (handState.RequestedTimeStamp + toOurs, handState.SampleTimeStamp + toOurs);
        }

        // A hand's (or else its controller's) position in the core's axes,
        // from the same frame's tracking the app drew it with; null if neither
        // is tracked.
        Vector3? Hand(OVRInput.Controller hand, OVRInput.Controller controller)
        {
            if (rig == null) rig = FindFirstObjectByType<OVRCameraRig>();
            var space = rig != null ? rig.trackingSpace : null;
            if (space == null) return null;
            var which = OVRInput.GetControllerPositionTracked(hand) ? hand
                      : OVRInput.GetControllerPositionTracked(controller) ? controller : OVRInput.Controller.None;
            if (which == OVRInput.Controller.None) return null;
            float* p = stackalloc float[3];
            Space.ToCore(room, space.TransformPoint(OVRInput.GetLocalControllerPosition(which)), p);
            return new Vector3(p[0], p[1], p[2]);
        }

        bool Sending()
        {
            HeadsetLinkState s;
            Native.onlooker_headset_link_get_state(link, &s);
            return s.video_open != 0;
        }

        // Asked in every frame of the app: is this the frame to draw the
        // phone's view in? The app draws its tracked things (hands,
        // controllers, what they hold) where the headset expects them at a
        // moment a little ahead, when the frame is shown (FrameClock). That
        // moment, in the phone's clock, is what the picture stands for. The
        // core picks the frame whose moment is nearest each camera image
        // the phone keeps.
        bool NextShot(double afterKey, out ExtraView.Shot shot)
        {
            shot = default;
            HeadsetLinkState s;
            Native.onlooker_headset_link_get_state(link, &s);
            // The phone asks for the distances in its `info`, and may stop asking.
            view?.SetDistances(forceDistances || s.takes_depth != 0);
            // And for pictures without the hands the headset draws.
            view?.LeaveOutHands(s.no_hands != 0);
            // And for where the wearer's head is.
            view?.TellWearer(s.takes_wearer != 0);
            if (s.clock_known == 0) return false;
            leadFromSystem = FrameClock.Lead(out lead);
            double display = Now + lead;
            Picture p;
            if (Native.onlooker_aligner_picture(aligner, display + s.clock_offset, FrameClock.Period, afterKey,
                                                1.0 / Tuning.Fps, &p) != Status.Ok)
                return false;
            shotDisplay = display;
            shot.Time = display + s.clock_offset;
            shot.PoseTime = p.pose_time;
            shot.Key = p.key_time;
            shot.Position = Space.PositionFromCore(room, p.position);
            shot.Rotation = Space.RotationFromCore(room, p.rotation);
            return true;
        }

        void Report()
        {
            AlignerState a;
            HeadsetLinkState s;
            Native.onlooker_aligner_get_state(aligner, &a);
            Native.onlooker_headset_link_get_state(link, &s);
            string pairing = a.locked != 0 ? $"paired ({a.pairings})" : a.aligned != 0 ? "aligning" : "waiting for readings";
            string video = view == null ? "no picture yet"
                : $"rendered {view.Rendered}, lost {view.Lost}, encoded {view.Submitted}, refused {view.Refused}, " +
                  $"sent {view.Sent}, left out {view.LeftOut}";
            Log.Info($"{pairing}; poses {s.poses}, pongs {s.pongs}, round trip {s.round_trip * 1000:F0} ms; " +
                     $"QR readings {readings} ({refusedReadings} refused); video {(s.video_open != 0 ? "open" : "closed")}, {video}; " +
                     $"frames {1.0 / FrameClock.Period:F0} a second, drawn for {lead * 1000:F1} ms on " +
                     $"(hands {FrameClock.HandGap * 1000:F1} ms after the head's time)" +
                     (leadFromSystem ? "" : " (the system does not say; taken as measured)") +
                     (s.takes_sound == 0 ? "; sound: the phone takes none"
                      : tap == null ? "; sound: no listener in the scene"
                      : $"; sound: {s.sound_sent} blocks sent, {s.sound_dropped} left out"));
            if (take != null)
            {
                take.Video(Now, view?.Rendered ?? 0, view?.Lost ?? 0, view?.Submitted ?? 0, view?.Refused ?? 0, view?.Sent ?? 0,
                           view?.LeftOut ?? 0, s.poses, s.pongs, s.round_trip, readings, refusedReadings,
                           a.locked != 0 ? "locked" : a.aligned != 0 ? "aligning" : "waiting");
                take.Flush();
            }
        }

        // The link's news: lost and back, a bye, an app too old. False if
        // the phone dropped the pairing and it is gone.
        bool WatchLink()
        {
            HeadsetLinkState s;
            Native.onlooker_headset_link_get_state(link, &s);
            if (s.old_version > 0 && !toldOld)
            {
                toldOld = true;
                Log.Error("the phone's app speaks an older protocol version: update it");
            }
            if (s.bye != 0 && s.bye_forget != 0)
            {
                Log.Info("the phone dropped the pairing; waiting for a code");
                Forget(false);
                Unpair();
                return false;
            }
            bool lost = s.lost != 0;
            if (lost != wasLost)
            {
                wasLost = lost;
                Log.Info(lost ? (s.bye != 0 ? "the phone said bye; calling it until it is back" : "the phone is lost; calling it")
                              : $"the phone is back (run {s.phone_sessions})");
            }
            return true;
        }

        // Closed on purpose: tell the phone, which then shows the link lost
        // at once. The pairing stays kept.
        void OnApplicationQuit()
        {
            if (link != IntPtr.Zero) Native.onlooker_headset_link_send_bye(link, 0);
        }

        void OnDestroy()
        {
            Unpair();
            qr.Stop();
            take?.Dispose();
            take = null;
        }

        // A start option, as in `am start ... --es onlooker_debug 192.168.1.2`.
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
            catch (Exception e)
            {
                Log.Warning($"could not read the start option '{key}': {e.Message}");
            }
#endif
            return null;
        }
    }
}
