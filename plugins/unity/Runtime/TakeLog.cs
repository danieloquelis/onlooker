// The take log: one JSON line for each thing that happened, in a file on
// the headset, so a take can be judged afterwards (docs/PLAN.md, step 6) and
// replayed through the core's aligner (core/tools/replay_main.cpp). The
// headset's own log buffer is no record: other services fill it, and a
// take's start had left it within minutes (2026-12-13).
//
// The lines the replay reads keep the spike's format (spikes/05-hardware-
// encode/Captures/take1.jsonl): `pair`, `qr` (Unity's axes, relative to the
// room anchor), the phone's messages as they came (`info`, `pong`, `pose`)
// with their arrival `hr`, and the aligner's `fit`, `lock`, `check` and
// `repair`, also in Unity's axes: heading turned the other way, z flipped
// (the replay compares them so; the first take logged the core's axes and
// read as 54 degrees out, 2026-12-13). Added for step 6: `frame` for each picture
// rendered, `video` each second, `room`. Times: `ht`, `hr` and `dt` are the
// headset's clock in seconds, `pt`, `key` and `from` the phone's.
//
// Written to <app files>/onlooker/take-<date>-<time>.jsonl, one file each
// time the app starts and pairs; docs/DEVELOPING.md says how to fetch it.

using System;
using System.Globalization;
using System.IO;
using System.Text;
using UnityEngine;

namespace Onlooker
{
    internal sealed unsafe class TakeLog : IDisposable
    {
        readonly StreamWriter file;
        readonly StringBuilder line = new StringBuilder(512);
        readonly byte[] message = new byte[512];
        public readonly string Path;

        TakeLog(string path)
        {
            Path = path;
            file = new StreamWriter(path, false, new UTF8Encoding(false)) { AutoFlush = false };
        }

        // A new log, or null if the file cannot be made (the take goes on without).
        public static TakeLog Open()
        {
            try
            {
                string folder = System.IO.Path.Combine(Application.persistentDataPath, "onlooker");
                Directory.CreateDirectory(folder);
                string path = System.IO.Path.Combine(folder, $"take-{DateTime.Now:yyyyMMdd-HHmmss}.jsonl");
                var log = new TakeLog(path);
                Log.Info($"take log: {path}");
                return log;
            }
            catch (Exception e)
            {
                Log.Warning($"no take log: {e.Message}");
                return null;
            }
        }

        // Written out once a second, so a killed app loses at most that.
        public void Flush()
        {
            lock (file) file.Flush();
        }

        public void Dispose()
        {
            lock (file) file.Dispose();
        }

        // ---------------------------------------------------------- the lines

        public void Pair(double ht, string host, int port, float sizeMm) =>
            Write(Begin("pair", ht).Text("h", host).Int("p", port).Num("s", sizeMm));

        public void Room(double ht, string what) => Write(Begin("room", ht).Text("state", what));

        public void Qr(double ht, Vector3 centre, Quaternion rotation, float width, float headTurn, float headTravel) =>
            Write(Begin("qr", ht).Vec("c", centre).Quat("r", rotation).Num("w", width).Num("hw", headTurn).Num("hv", headTravel));

        // A message from the phone, encoded again by the core exactly as the
        // protocol has it, with its arrival time added.
        public void Message(in Message m, double arrival)
        {
            Status status;
            UIntPtr written;
            fixed (byte* b = message)
            fixed (Message* mp = &m)
            {
                switch ((MessageType)m.type)
                {
                    case MessageType.Pose:
                        status = Native.onlooker_encode_pose(m.pt, mp->position, mp->rotation, m.state, m.epoch, m.key,
                                                             b, (UIntPtr)message.Length, &written);
                        break;
                    case MessageType.Pong:
                        status = Native.onlooker_encode_pong(m.id, m.ts, m.pt, b, (UIntPtr)message.Length, &written);
                        break;
                    case MessageType.Info:
                        float* lever = stackalloc float[3];
                        for (int i = 0; i < 3; i++) lever[i] = mp->lever[i] * 1000f;
                        status = Native.onlooker_encode_info(mp->model, m.qr_mm, lever, m.has_intr != 0 ? mp->intr : null, m.sound,
                                                             m.depth, m.no_hands, mp->world, m.pt, b, (UIntPtr)message.Length, &written);
                        break;
                    default:
                        return;
                }
                if (status != Status.Ok) return;
                // `{...}` becomes `{...,"hr":arrival}`.
                string text = Encoding.UTF8.GetString(b, (int)written - 1);
                line.Clear().Append(text).Append(",\"hr\":").Append(Format(arrival)).Append('}');
            }
            WriteLine();
        }

        public void Event(in AlignerEvent e)
        {
            fixed (AlignerEvent* p = &e)
            {
                switch ((EventKind)e.kind)
                {
                    case EventKind.Fit:
                        Write(Begin("fit", e.time).Int("n", e.points).Int("used", e.used).Num("heading", -e.heading_degrees)
                              .Unity("offset", p->offset).Num("rms", e.error).Num("span", e.span).Num("doubt", e.doubt)
                              .Text("from", From(e.from)).Num("delay", e.delay).Num("scale", e.scale).Int("epoch", e.epoch)
                              .Bool("offsetOnly", e.offset_only != 0));
                        break;
                    case EventKind.Lock:
                        Write(Begin("lock", e.time).Int("n", e.used).Num("heading", -e.heading_degrees).Unity("offset", p->offset)
                              .Num("rms", e.error).Num("span", e.span).Num("doubt", e.doubt).Text("from", From(e.from))
                              .Num("delay", e.delay).Unity("centre", p->centre));
                        break;
                    case EventKind.Check:
                        Write(Begin("check", e.time).Num("err", e.check_error).Num("dist", e.distance).Bool("new", e.arrival != 0)
                              .Unity("c", p->seen).Unity("pred", p->predicted));
                        break;
                    case EventKind.Repair:
                        Write(Begin("repair", e.time));
                        break;
                }
            }
        }

        // One picture rendered. `pt` is the time it carries: the moment its
        // content stands for, in the phone's clock, which is the display
        // time of the frame it was drawn in (`dt`, headset clock) plus the
        // clock's offset then (`off`, phone minus headset; 0 if not yet
        // known). `key` is the phone's key image it is meant for, `from` the
        // time of the phone pose it was drawn from, `ht` when rendering
        // ended. `lh` and `rh` are where the hands were, in the core's axes
        // (absent when not tracked), and `lt` and `rt` the two times the
        // headset states for each hand's pose, headset clock: asked for,
        // and seen by its cameras.
        public void Frame(double ht, double pt, double key, double from, double dt, double clockOffset, bool clockKnown,
                          Vector3? left, (double requested, double sample)? leftTimes,
                          Vector3? right, (double requested, double sample)? rightTimes)
        {
            var b = Begin("frame", ht).Num("pt", pt).Num("key", key).Num("from", from).Num("dt", dt)
                .Num("off", clockKnown ? clockOffset : 0.0).Bool("clock", clockKnown);
            if (left.HasValue) b.Vec("lh", left.Value);
            if (leftTimes.HasValue) b.Pair("lt", leftTimes.Value.requested, leftTimes.Value.sample);
            if (right.HasValue) b.Vec("rh", right.Value);
            if (rightTimes.HasValue) b.Pair("rt", rightTimes.Value.requested, rightTimes.Value.sample);
            Write(b);
        }

        public void Video(double ht, long rendered, long lost, long encoded, long refused, long sent, long leftOut,
                          ulong poses, ulong pongs, double roundTrip, int readings, int refusedReadings, string pairing) =>
            Write(Begin("video", ht).Long("rendered", rendered).Long("lost", lost).Long("encoded", encoded)
                  .Long("refused", refused).Long("sent", sent).Long("leftOut", leftOut).Long("poses", (long)poses)
                  .Long("pongs", (long)pongs).Num("rtt", roundTrip).Int("qr", readings).Int("qrRefused", refusedReadings)
                  .Text("pairing", pairing));

        // ------------------------------------------------------------ writing

        static string From(int from) => from == 2 ? "orientation" : from == 1 ? "positions" : "none";

        TakeLog Begin(string type, double ht)
        {
            line.Clear().Append("{\"t\":\"").Append(type).Append("\",\"ht\":").Append(Format(ht));
            return this;
        }

        StringBuilder Key(string key) => line.Append(",\"").Append(key).Append("\":");
        TakeLog Num(string key, double v) { Key(key).Append(Format(v)); return this; }
        TakeLog Int(string key, int v) { Key(key).Append(v.ToString(CultureInfo.InvariantCulture)); return this; }
        TakeLog Long(string key, long v) { Key(key).Append(v.ToString(CultureInfo.InvariantCulture)); return this; }
        TakeLog Bool(string key, bool v) { Key(key).Append(v ? "true" : "false"); return this; }
        TakeLog Text(string key, string v) { Key(key).Append('"').Append(v.Replace("\\", "\\\\").Replace("\"", "\\\"")).Append('"'); return this; }
        TakeLog Pair(string key, double a, double b) { Key(key).Append('[').Append(Format(a)).Append(',').Append(Format(b)).Append(']'); return this; }
        TakeLog Vec(string key, Vector3 v) { Key(key).Append('[').Append(Format(v.x)).Append(',').Append(Format(v.y)).Append(',').Append(Format(v.z)).Append(']'); return this; }

        TakeLog Quat(string key, Quaternion q)
        {
            Key(key).Append('[').Append(Format(q.x)).Append(',').Append(Format(q.y)).Append(',').Append(Format(q.z)).Append(',').Append(Format(q.w)).Append(']');
            return this;
        }

        // A point from the core, in Unity's axes.
        TakeLog Unity(string key, float* v) => Vec(key, new Vector3(v[0], v[1], -v[2]));

        TakeLog Arr(string key, float* v, int n)
        {
            Key(key).Append('[');
            for (int i = 0; i < n; i++)
            {
                if (i > 0) line.Append(',');
                line.Append(Format(v[i]));
            }
            line.Append(']');
            return this;
        }

        static string Format(double v) =>
            double.IsFinite(v) ? v.ToString("0.######", CultureInfo.InvariantCulture) : "0";

        void Write(TakeLog _) { line.Append('}'); WriteLine(); }

        void WriteLine()
        {
            lock (file) file.WriteLine(line.ToString());
        }
    }
}
