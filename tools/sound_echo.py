#!/usr/bin/env python3
"""Looks for the headset app's sound twice in a recording made with both
sources (DESIGN.md, "Sound"): once as the headset sent it, and once as the
phone's microphone heard it from the headset's speakers.

    tools/sound_echo.py <video>

The two can be told apart when the app's sound differs between the two
channels (a sound off to one side of the wearer): the microphone's sound is
the same in both, so left minus right holds the headset's copy alone. That
is matched against left plus right, which holds both copies, at every delay
from 20 to 300 ms. Needs ffmpeg. Python's standard library only, so it
takes about a second for each sound.

The mark (written 2026-12-14, before the timestamp was corrected): no
second copy stronger than a tenth of the first. A copy nearer than 20 ms
cannot be told from the first by this method.
"""
import array
import subprocess
import sys

RATE = 24000
NEAR, FAR = 0.020, 0.300     # seconds: where a second copy is looked for
LOUD, QUIET = 0.05, 0.02     # of full scale: a sound begins above, after 120 ms below
SIDED = 0.004                # of full scale: less than this between the channels is the microphone alone
MARK = 0.10


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    raw = subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-i", sys.argv[1], "-vn", "-ac", "2",
                          "-ar", str(RATE), "-f", "s16le", "-"], capture_output=True, check=True).stdout
    a = array.array("h")
    a.frombytes(raw[:len(raw) // 4 * 4])
    mid = [(x + y) / 65536 for x, y in zip(a[0::2], a[1::2])]
    side = [(x - y) / 65536 for x, y in zip(a[0::2], a[1::2])]
    n, w = len(mid), RATE // 100
    loud = [max(abs(x) for x in mid[i:i + w]) for i in range(0, n - w, w)]
    sided = [max(abs(x) for x in side[i:i + w]) for i in range(0, n - w, w)]
    starts, quiet = [], 99
    for i, e in enumerate(loud):
        if e > LOUD and quiet >= 12:
            starts.append(i)
        quiet = quiet + 1 if e < QUIET else 0

    span, near, far = int(0.2 * RATE), int(NEAR * RATE), int(FAR * RATE)
    found = []
    print(f"{n / RATE:.1f} s of sound, {len(starts)} loud moments")
    for i in starts:
        t = i / 100
        first = int((t - 0.01) * RATE)
        if first < 0 or first + span + far > n:
            continue
        if max(sided[i:i + 15]) < SIDED:
            print(f"  {t:6.2f} s: the same in both channels (the microphone alone, or a sound straight ahead)")
            continue
        s = side[first:first + span]

        def match(lag):
            return abs(sum(x * y for x, y in zip(s, mid[first + lag:first + lag + span])))

        zero = max(match(lag) for lag in range(-48, 49, 2))
        best = max(range(near, far, 2), key=match)
        best = max(range(best - 2, best + 3), key=match)
        strength = match(best) / zero if zero else 0
        found.append((best / RATE * 1000, strength))
        print(f"  {t:6.2f} s: strongest second copy {best / RATE * 1000:.1f} ms later, {strength:.2f} of the first")
    if not found:
        print("no sound that differs between the channels: nothing to judge")
        return
    over = sorted(lag for lag, strength in found if strength > MARK)
    if over:
        print(f"second copy in {len(over)} of {len(found)} sounds: {over[len(over) // 2]:.1f} ms later (median; "
              f"{over[0]:.1f} to {over[-1]:.1f}); mark none over {MARK:.2f}: FAIL")
    else:
        print(f"no second copy over {MARK:.2f} of the first in {len(found)} sounds; mark: PASS")


if __name__ == "__main__":
    main()
