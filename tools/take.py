#!/usr/bin/env python3
"""Judges a take against step 6's check (docs/PLAN.md, step 6).

    tools/take.py --headset take-....jsonl [--phone take-....jsonl] [--video Onlooker-....mov]
                  [--stills <folder>]

The logs are the headset's (plugins/unity/Runtime/TakeLog.cs) and the phone's
(apps/ios/OnlookerKit/Sources/OnlookerKit/Session/TakeLog.swift);
docs/DEVELOPING.md says how to fetch them and the video. Each mark below is
judged from what the logs hold; a mark they cannot judge says so, and is not
a pass.

  1. Pictures: 30 a second, none lost. Over the recording (or, without one,
     the time after pairing): pictures shown a second on the phone; every
     picture the headset rendered reached the phone's screen; and every
     camera image the phone kept for a picture (its key images) got one.
  2. A fast hand: the headset draws a hand where it expects it at the
     moment a frame is shown, and the picture carries that moment; the phone
     lays it over the camera image taken nearest to it. The miss is the
     hand's speed times the gap between the two, frame by frame. How well
     the headset's expectation holds is not in those times. A stretch of the
     take where the phone is waved in a tracked hand measures it: the phone
     knows where it was at each moment, so the hand's drawn positions can be
     set against it. With --video and --stills, the frames with the largest
     misses are written out to be looked at.
     The first take's logs (2026-12-13, no `key` in a frame's line) have no
     moment: there a picture carried its phone pose's time, and the gap is
     from that to the rendering.
  3. Pairing: from the headset's first reading of the code to the lock.
  4. A re-scan about 2 m from the pairing spot: how far the code is from
     where the alignment puts it.

Python 3, standard library only; --video needs ffprobe and ffmpeg.
"""

import argparse
import bisect
import json
import math
import os
import statistics
import subprocess
import sys

# The marks, from docs/PLAN.md step 6 except where said.
PICTURES_A_SECOND = 30.0
PICTURES_SLACK = 0.5            # 29.5 a second or more counts as 30
PAIRING_SECONDS = 8.0
RESCAN_DISTANCE = 2.0           # metres from the pairing spot
RESCAN_DISTANCE_SLACK = 0.25    # a re-scan from 1.75 m on counts
RESCAN_ERROR = 0.05             # metres
# Not in the plan, which says "content stays on a fast hand in every frame":
# proposed 2026-12-13 as half a finger's length, to be confirmed before the
# take. A fast hand: 1 m/s or more (a quick reach).
HAND_MISS = 0.02                # metres
FAST_HAND = 1.0                 # metres a second
# The hands' own timing, from the phone waved in a hand. Chosen, not
# measured: the phone counts as waved from 0.3 m/s; 2 s of frames at least;
# the hand's velocity must follow the phone's to within 40% of its speed,
# and the best shift must beat one 40 ms away by a tenth. Velocities are
# taken over 35 ms either side.
WAVE_SPEED = 0.3                # metres a second
WAVE_FRAMES = 60
WAVE_FIT = 0.4
WAVE_SHARP = 0.9
VELOCITY_HALF_WINDOW = 0.035    # seconds


def read(path):
    lines = []
    if not path:
        return lines
    with open(path, encoding="utf-8") as f:
        for raw in f:
            raw = raw.strip()
            if not raw.startswith("{"):
                continue
            try:
                lines.append(json.loads(raw))
            except json.JSONDecodeError:
                pass   # a line cut short by the app stopping
    return lines


def of(lines, kind):
    return [v for v in lines if v.get("t") == kind]


def verdict(ok):
    return "PASS" if ok else "FAIL"


def recording_marks(phone, video):
    """The phone's log lines that begin and end the recording in `video`, or
    the first recording if no video is named; None without one."""
    marks = [v for v in phone if v.get("t") in ("record", "recordEnd")]
    for start, end in zip(marks, marks[1:]):
        if start["t"] != "record" or end["t"] != "recordEnd":
            continue
        if not video or os.path.basename(video) == start.get("file"):
            return start, end
    return None


def recording(phone, video):
    """The phone times (start, end) of that recording, and its file."""
    marks = recording_marks(phone, video)
    return (marks[0]["pt"], marks[1]["pt"], marks[0].get("file")) if marks else None


def sound(phone, video):
    """The sound in the recording: the headset app's (PROTOCOL.md, "Sound"),
    the phone's microphone, or both (DESIGN.md, "Sound"). Not
    one of step 6's marks: it says what the phone wrote and what the file
    holds. Whether a sound and its picture are in step is not in the logs."""
    lines = []
    marks = recording_marks(phone, video)
    if marks and "soundRate" in marks[0]:
        start, end = marks
        rate = start["soundRate"]
        chosen = start.get("sources")
        if chosen:
            lines.append(f"   sound: chosen '{chosen}'; the phone's microphone "
                         f"{'listening' if start.get('microphone') else 'not listening'}")
        if not rate:
            lines.append("   sound: no source's had come when the recording began")
        else:
            lines.append(
                f"   sound: {end.get('soundSamples', 0) / rate:.1f} s written, {rate} samples a second, "
                f"{start.get('soundChannels', 0)} channels; {end.get('soundDropped', 0)} packets not written")
            # A source's counts are in its own samples; the headset's rate is
            # the file's when its sound was coming at the start.
            lines.append(
                f"   sound from the headset: {end.get('soundBreaks', 0)} breaks "
                f"({1000 * end.get('soundSilence', 0) / rate:.0f} ms of silence put in, "
                f"{1000 * end.get('soundSkipped', 0) / rate:.0f} ms left out), "
                f"{1000 * end.get('soundLate', 0) / rate:.0f} ms too late for the track")
            heard = [v for v in of(phone, "microphoneFormat") if v["pt"] <= end["pt"]]
            if start.get("microphone") and heard:
                own = heard[-1]["rate"]
                lines.append(
                    f"   sound from the phone's microphone ({own} samples a second, {heard[-1]['channels']} channel(s)): "
                    f"{end.get('microphoneBreaks', 0)} breaks "
                    f"({1000 * end.get('microphoneSilence', 0) / own:.0f} ms of silence put in, "
                    f"{1000 * end.get('microphoneSkipped', 0) / own:.0f} ms left out), "
                    f"{1000 * end.get('microphoneLate', 0) / rate:.0f} ms too late for the track")
            asked = [v for v in of(phone, "microphone") if v.get("on")]
            if asked and heard:
                first = next((h for h in heard if h["pt"] >= asked[-1]["pt"]), None)
                if first:
                    lines.append(f"   the microphone's first sound {1000 * (first['first'] - asked[-1]['pt']):.0f} ms "
                                 f"after it was asked to listen; the system says its input latency is "
                                 f"{1000 * first.get('latency', 0):.1f} ms")
    elif marks:
        lines.append("   sound: the phone's log does not say (an app from before 2026-12-14)")
    if video:
        probe = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "a", "-show_entries",
                                "stream=codec_name,sample_rate,channels,duration", "-of", "csv=p=0", video],
                               capture_output=True, text=True, check=False)
        tracks = [line.split(",") for line in probe.stdout.split() if line.strip()]
        if not tracks:
            lines.append("   video file: no sound track")
        for codec, rate, channels, duration in (t for t in tracks if len(t) == 4):
            lines.append(f"   video file: sound track, {codec}, {rate} samples a second, {channels} channels, "
                         f"{float(duration):.1f} s")
    return lines


def pictures(headset, phone, span_times):
    """Mark 1."""
    out = []
    shown = of(phone, "picture")
    if not shown:
        return ["1. Pictures: no phone log with pictures; not judged"], False
    if span_times:
        span = [v for v in shown if span_times[0] <= v["pt"] <= span_times[1]]
        what = f"the recording {span_times[2]}"
    else:
        locks = of(headset, "lock")
        span = shown
        what = "the time pictures came"
    start, end = span[0]["pt"], span[-1]["pt"]
    seconds = max(end - start, 1e-6)
    rate = (len(span) - 1) / seconds
    # A second with too few, the worst one.
    per_second = {}
    for v in span:
        per_second.setdefault(int(v["pt"] - start), 0)
        per_second[int(v["pt"] - start)] += 1
    whole = [n for s, n in per_second.items() if s < int(seconds)]
    worst = min(whole) if whole else len(span)
    # Lost: rendered on the headset, never shown on the phone.
    first, last = min(v["for"] for v in span), max(v["for"] for v in span)
    frames = [v for v in of(headset, "frame") if first <= v["pt"] <= last]
    rendered = {round(v["pt"], 4) for v in frames}
    arrived = {round(v["for"], 4) for v in span}
    unmatched = [v for v in of(phone, "unmatched") if start <= v["pt"] <= end]
    # Key images the headset drew no picture for: gaps in the key images its
    # pictures were for (the first take's logs: in the poses' times).
    drawn = sorted({round(v.get("key", v["pt"]), 4) for v in frames})
    skipped = sum(round((b - a) * PICTURES_A_SECOND) - 1 for a, b in zip(drawn, drawn[1:])
                  if (b - a) * PICTURES_A_SECOND > 1.5)
    lost = len(rendered - arrived) if rendered else None
    video = of(headset, "video")
    counted_lost = (video[-1]["lost"] + video[-1]["refused"] + video[-1]["leftOut"]) if video else None
    ok_rate = rate >= PICTURES_A_SECOND - PICTURES_SLACK
    ok_lost = lost == 0 and not unmatched
    out.append(f"1. Pictures over {what}, {seconds:.1f} s: {rate:.2f} a second (worst whole second {worst}); "
               f"mark {PICTURES_A_SECOND:.0f} a second: {verdict(ok_rate)}")
    if lost is None:
        out.append("   lost: no headset frame lines in that time; not judged")
        ok_lost = False
    else:
        ok_lost = ok_lost and skipped == 0
        out.append(f"   rendered on the headset {len(rendered)}, shown on the phone {len(arrived & rendered)}, "
                   f"lost on the way {lost}, without a camera image {len(unmatched)}, "
                   f"key images the headset drew no picture for {skipped}; "
                   f"headset counters lost+refused+left out {counted_lost}; mark none lost: {verdict(ok_lost)}")
    return out, ok_rate and ok_lost


def phone_track(headset):
    """Where the phone was, in the headset's room, at any phone time: from
    its poses and the alignment locked first. Core axes, as the hands are.
    None without a lock."""
    locks = of(headset, "lock")
    poses = sorted((v for v in of(headset, "pose") if v.get("s") == 2), key=lambda v: v["pt"])
    if not locks or len(poses) < 2:
        return None
    # The log has the lock in Unity's axes: the heading turned the other way.
    heading = math.radians(-locks[0]["heading"])
    cos, sin = math.cos(heading), math.sin(heading)
    times = [v["pt"] for v in poses]

    def at(t):
        i = bisect.bisect_left(times, t)
        if i <= 0 or i >= len(poses):
            return None
        a, b = poses[i - 1], poses[i]
        if b["pt"] - a["pt"] > 0.1 or a.get("e") != b.get("e"):
            return None
        f = (t - a["pt"]) / (b["pt"] - a["pt"])
        x, y, z = (a["p"][k] + f * (b["p"][k] - a["p"][k]) for k in range(3))
        return (cos * x + sin * z, y, -sin * x + cos * z)   # the offset does not matter to a speed

    def velocity(t):
        a, b = at(t - VELOCITY_HALF_WINDOW), at(t + VELOCITY_HALF_WINDOW)
        if a is None or b is None:
            return None
        return tuple((b[k] - a[k]) / (2 * VELOCITY_HALF_WINDOW) for k in range(3))

    return velocity


def hand_timing(headset):
    """How far the drawn hands are from the moment their picture carries,
    from a stretch where the phone is waved in a tracked hand. Returns
    (seconds, lines): seconds is None when there is no such stretch.
    Positive: the drawn hand is where the real one got to later."""
    velocity = phone_track(headset)
    frames = [v for v in of(headset, "frame") if v.get("clock")]
    if velocity is None or not frames:
        return None, []
    best = None
    for hand in ("lh", "rh"):
        seen = [(v["pt"], v[hand]) for v in frames if hand in v]
        # The hand's velocity at the middle of each pair of frames.
        moving = []
        for (ta, pa), (tb, pb) in zip(seen, seen[2:]):
            if not 0 < tb - ta <= 0.12:
                continue
            t = (ta + tb) / 2
            phone = velocity(t)
            if phone is None or math.hypot(*phone) < WAVE_SPEED:
                continue
            moving.append((t, tuple((pb[k] - pa[k]) / (tb - ta) for k in range(3))))
        if len(moving) < WAVE_FRAMES:
            continue
        curve = []
        for shift_ms in range(-120, 121, 2):
            shift = shift_ms / 1000
            total, n, energy = 0.0, 0, 0.0
            for t, hand_velocity in moving:
                phone = velocity(t + shift)
                if phone is None:
                    continue
                total += sum((hand_velocity[k] - phone[k]) ** 2 for k in range(3))
                energy += sum(c * c for c in phone)
                n += 1
            if n >= WAVE_FRAMES:
                curve.append((math.sqrt(total / n), shift, math.sqrt(energy / n)))
        if not curve:
            continue
        residual, shift, speed = min(curve)
        edge = min(c[0] for c in curve if abs(c[1] - shift) >= 0.04) if any(abs(c[1] - shift) >= 0.04 for c in curve) else residual
        # The hand moves with the phone, and the answer is not flat.
        if residual < WAVE_FIT * speed and residual < WAVE_SHARP * edge and (best is None or residual / speed < best[0]):
            best = (residual / speed, shift, hand, len(moving), speed, residual)
    if best is None:
        return None, ["   the hands' own timing: no stretch with the phone waved in a tracked hand; not measured"]
    _, shift, hand, n, speed, residual = best
    side = "left" if hand == "lh" else "right"
    return shift, [f"   the hands' own timing, from {n} frames with the phone waved in the {side} hand "
                   f"({speed:.1f} m/s, the two apart by {residual:.2f} m/s at best): the drawn hand is where the real "
                   f"one {'gets to' if shift >= 0 else 'was'} {abs(1000 * shift):.0f} ms "
                   f"{'after' if shift >= 0 else 'before'} the moment its picture carries"]


def hands(headset, phone, span_times):
    """Mark 2. Returns lines, pass, and the frames with the largest misses."""
    frames = [v for v in of(headset, "frame") if v.get("clock")]
    if span_times:
        frames = [v for v in frames if span_times[0] - 1 <= v["pt"] <= span_times[1]]
    if len(frames) < 2:
        return ["2. A fast hand: no frames with a known clock; not judged"], False, []
    moments = "key" in frames[-1]
    out = []
    if moments:
        # The camera image each picture was laid over, from the phone's log.
        images = {round(v["for"], 4): v["image"] for v in of(phone, "picture") if "image" in v}
        frames = [v for v in frames if round(v["pt"], 4) in images]
        if len(frames) < 2:
            return ["2. A fast hand: the phone's log does not say which camera image each picture went over; "
                    "not judged"], False, []
        shift, timing = hand_timing(headset)

        def lag(v):
            return v["pt"] - images[round(v["pt"], 4)]
        lags = [lag(v) for v in frames]
        size = sorted(abs(x) for x in lags)
        out.append(f"2. A fast hand: each picture's moment {1000 * statistics.median(size):.1f} ms from the camera image "
                   f"under it (median; 95th percentile {1000 * size[int(0.95 * (len(size) - 1))]:.1f} ms, "
                   f"most {1000 * size[-1]:.1f} ms), {len(frames)} frames")
        asked = [t[0] - v["dt"] for v in frames for t in (v.get("lt"), v.get("rt")) if t]
        carried = [t[0] - t[1] for v in frames for t in (v.get("lt"), v.get("rt")) if t]
        if carried:
            out.append(f"   the headset says of its hands: seen {1000 * statistics.median(carried):.0f} ms before the moment "
                       f"they are drawn for (median), which is {1000 * abs(statistics.median(asked)):.1f} ms from the "
                       f"picture's moment")
        out += timing
        when = "dt"
    else:
        shift = None

        def lag(v):
            return v["ht"] + v["off"] - v["pt"]
        lags = [lag(v) for v in frames]
        out.append(f"2. A fast hand: picture rendered {1000 * statistics.median(lags):.0f} ms after the camera image "
                   f"under it (median; 95th percentile {1000 * sorted(lags)[int(0.95 * (len(lags) - 1))]:.0f} ms, "
                   f"most {1000 * max(lags):.0f} ms), {len(frames)} frames")
        when = "ht"
    misses = []   # (miss, speed, lag, frame)
    for a, b in zip(frames, frames[1:]):
        dt = b[when] - a[when]
        if dt <= 0 or dt > 0.2:
            continue
        for hand in ("lh", "rh"):
            if hand in a and hand in b:
                speed = math.dist(a[hand], b[hand]) / dt
                misses.append((speed * abs(lag(b) + (shift or 0.0)), speed, lag(b) + (shift or 0.0), b))
    fast = [m for m in misses if m[1] >= FAST_HAND]
    if not fast:
        out.append(f"   no hand moved at {FAST_HAND:.1f} m/s or more; not judged")
        return out, False, []
    worst = max(fast, key=lambda m: m[0])
    over = sum(1 for m in fast if m[0] > HAND_MISS)
    ok = over == 0
    out.append(f"   {len(fast)} hand-frames at {FAST_HAND:.1f} m/s or more (fastest {max(m[1] for m in fast):.1f} m/s); "
               f"largest miss {100 * worst[0]:.1f} cm at {worst[1]:.1f} m/s; {over} over the mark; "
               f"mark {100 * HAND_MISS:.0f} cm (proposed): {verdict(ok)}")
    if not moments:
        out.append("   leaves out the headset's prediction of its hands: look at the stills")
    elif shift is None:
        out.append("   by the times alone; how well the headset places its hands is not in them: look at the stills")
    else:
        out.append("   with the hands' own timing, as measured above, counted in")
    return out, ok, sorted(fast, key=lambda m: -m[0])[:6]


def pairing(headset, phone):
    """Mark 3."""
    out = []
    locks = of(headset, "lock")
    if not locks:
        return ["3. Pairing: no lock in the headset log; not judged"], False
    lock = locks[0]
    # A phone app started again shows a new code, and the headset starts the
    # pairing afresh (a `pair` line): the time runs from the last of those.
    starts = [v["ht"] for v in of(headset, "pair") if v["ht"] <= lock["ht"]]
    since = starts[-1] if starts else 0.0
    readings = [v for v in of(headset, "qr") if since <= v["ht"] <= lock["ht"]]
    if not readings:
        return ["3. Pairing: no reading of the code before the lock; not judged"], False
    first = readings[0]["ht"]
    took = lock["ht"] - first
    ok = took <= PAIRING_SECONDS
    out.append(f"3. Pairing: {took:.1f} s from the first reading of the code to the lock, {len(readings)} readings, "
               f"fit {1000 * lock.get('rms', 0):.1f} mm; mark {PAIRING_SECONDS:.0f} s: {verdict(ok)}")
    if len(starts) > 1:
        out.append(f"   the code changed {len(starts) - 1} time(s) before the lock (the phone's app started again); "
                   f"timed from the last")
    poses = [v for v in of(headset, "pose") if since <= v["hr"] <= lock["ht"]]
    if poses and poses[0]["hr"] > first + 1:
        out.append(f"   the phone's first pose came {poses[0]['hr'] - first:.1f} s after the first reading")
    hello = of(phone, "hello")
    if hello:
        out.append(f"   the phone heard {len(hello)} hello(s); the first at phone time {hello[0]['pt']:.1f}")
    return out, ok


def rescan(headset):
    """Mark 4."""
    checks = [v for v in of(headset, "check") if v.get("new")]
    far = [v for v in checks if v["dist"] >= RESCAN_DISTANCE - RESCAN_DISTANCE_SLACK]
    if not far:
        near = max((v["dist"] for v in checks), default=0.0)
        return [f"4. Re-scan: none {RESCAN_DISTANCE - RESCAN_DISTANCE_SLACK:.2f} m or more from the pairing spot "
                f"(farthest {near:.2f} m); not judged"], False
    worst = max(far, key=lambda v: v["err"])
    ok = all(v["err"] <= RESCAN_ERROR for v in far)
    lines = [f"4. Re-scan: {len(far)} at {min(v['dist'] for v in far):.2f} to {max(v['dist'] for v in far):.2f} m; "
             f"worst {100 * worst['err']:.1f} cm at {worst['dist']:.2f} m; mark {100 * RESCAN_ERROR:.0f} cm: {verdict(ok)}"]
    return lines, ok


def stills(video, phone, worst, folder, span_times):
    """The video frames of the largest hand misses, for the eye."""
    recorded = [v for v in of(phone, "picture") if span_times and span_times[0] <= v["pt"] <= span_times[1]]
    if not recorded or not video:
        return ["   stills: need the phone log and the video of a recording"]
    # The recording's frames carry the times of the camera images, from the first.
    first = recorded[0]["for"]
    os.makedirs(folder, exist_ok=True)
    out = []
    for i, (miss, speed, lag, frame) in enumerate(worst):
        at = frame["pt"] - first
        if at < 0:
            continue
        name = os.path.join(folder, f"hand-{i + 1}-{100 * miss:.0f}cm.png")
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-ss", f"{at:.3f}", "-i", video, "-frames:v", "1", name],
                       check=False)
        out.append(f"   still {name}: {at:.2f} s into the video, hand at {speed:.1f} m/s, {1000 * lag:.0f} ms")
    return out


def video_gaps(video):
    if not video:
        return []
    probe = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pts_time",
                            "-of", "csv=p=0", video], capture_output=True, text=True, check=False)
    times = sorted(float(t) for t in probe.stdout.split() if t.strip())
    if len(times) < 2:
        return ["   video: no frames read"]
    gaps = [b - a for a, b in zip(times, times[1:])]
    long_gaps = [g for g in gaps if g > 1.5 / PICTURES_A_SECOND]
    return [f"   video file: {len(times)} frames over {times[-1] - times[0]:.1f} s, "
            f"{(len(times) - 1) / (times[-1] - times[0]):.1f} a second, {len(long_gaps)} gaps longer than 1.5 frames"
            + (f" (longest {1000 * max(long_gaps):.0f} ms)" if long_gaps else "")]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--headset", required=True)
    parser.add_argument("--phone")
    parser.add_argument("--video")
    parser.add_argument("--stills", help="folder for the frames of the largest hand misses")
    args = parser.parse_args()
    headset, phone = read(args.headset), read(args.phone)
    span_times = recording(phone, args.video)

    results = []
    lines, ok = pictures(headset, phone, span_times); results.append(ok); print("\n".join(lines))
    print("\n".join(video_gaps(args.video)))
    print("\n".join(sound(phone, args.video)))
    lines, ok, worst = hands(headset, phone, span_times); results.append(ok); print("\n".join(lines))
    if args.stills and worst:
        print("\n".join(stills(args.video, phone, worst, args.stills, span_times)))
    lines, ok = pairing(headset, phone); results.append(ok); print("\n".join(lines))
    lines, ok = rescan(headset); results.append(ok); print("\n".join(lines))
    print(f"\nStep 6: {sum(results)} of 4 marks passed")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
