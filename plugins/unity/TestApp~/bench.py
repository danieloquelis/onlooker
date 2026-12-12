#!/usr/bin/env python3
"""Turns the logs of bench runs into the table in DESIGN.md ("The extra view").

    bench.py <logcat.txt> [<logcat.txt> ...]

Each log is one run_bench.sh run. The package logs a line when each stage of
the phone's view starts and one when it ends (`Onlooker: bench ...`); the test
app logs its load (`TESTAPP load ...`); the system logs a line every second
(tag VrApi) with frames shown and the display's rate (`FPS=shown/rate`), late
frames (`Stale`), GPU and CPU use. Rows are kept apart by scene and display
rate (the test app's `testapp_hz` start option). For each
stage this takes the system's seconds inside it, less the first and the last,
and leaves out the first time through the stages, which has the
start-up hitches (DESIGN.md, "Traps").
"""
import re
import sys
from collections import defaultdict
from datetime import datetime


def stamp(line):
    # logcat -v time has no year.
    return datetime.strptime("2000-" + line[:18], "%Y-%m-%d %H:%M:%S.%f").timestamp()


def num(text, name):
    m = re.search(r"(?<![\w%])" + re.escape(name) + r"=([-\d.]+)", text)
    return float(m.group(1)) if m else 0.0


rows = defaultdict(list)
header = []
for path in sys.argv[1:]:
    lines = open(path, errors="replace").read().splitlines()
    scene = "plain"
    system, stages = [], []
    start = None
    for line in lines:
        if "VrApi" in line and "FPS=" in line:
            rate = int(re.search(r"FPS=\d+/(\d+)", line).group(1))
            system.append((stamp(line), num(line, "Stale"), num(line, "GPU%"), num(line, "CPU%"), rate))
        elif "TESTAPP load" in line:
            scene = "heavy" if int(re.search(r"load (\d+)", line).group(1)) > 0 else "plain"
        elif "Onlooker: bench stage" in line:
            start = stamp(line)
        elif "Onlooker: bench result" in line and start is not None:
            text = line.split("bench result ")[1]
            stages.append((start, stamp(line), re.search(r"stage=(\w+)", text).group(1), text))
        elif "Onlooker: picture" in line or "Onlooker: encoder" in line:
            text = line.split("Onlooker: ")[1]
            if text not in header:
                header.append(text)
    seen = defaultdict(int)
    for begin, end, stage, text in stages:
        seen[stage] += 1
        if seen[stage] == 1:
            continue
        inside = [s for s in system if begin + 1 <= s[0] <= end - 1]
        if not inside:
            continue
        n = len(inside)
        rates = [s[4] for s in inside]
        rate = max(set(rates), key=rates.count)
        rows[(scene, rate, stage)].append({
            "fps": num(text, "fps"), "p95": num(text, "p95"), "p99": num(text, "p99"),
            "late": sum(s[1] for s in inside) / n, "gpu": 100 * sum(s[2] for s in inside) / n,
            "cpu": 100 * sum(s[3] for s in inside) / n, "rendered": num(text, "rendered"),
            "encoded": num(text, "encoded"), "lost": num(text, "lost") + num(text, "refused"),
            "mbit": num(text, "kbits") / 1000,
        })

for h in header:
    print(h)
print(f"{'scene':6} {'Hz':>3} {'view':7} {'runs':>4} {'app fps':>7} {'p95 ms':>6} {'p99 ms':>6} {'late/s':>6} {'GPU %':>5} {'CPU %':>5} "
      f"{'rendered/s':>10} {'encoded/s':>9} {'lost':>4} {'Mbit/s':>6}")
for scene, rate in sorted({(k[0], k[1]) for k in rows}, key=lambda k: (k[0] != "plain", k[1])):
    for stage in ("Off", "Render", "Readback", "Encode"):
        got = rows.get((scene, rate, stage))
        if not got:
            continue
        a = {k: sum(r[k] for r in got) / len(got) for k in got[0]}
        print(f"{scene:6} {rate:3d} {stage:7} {len(got):4d} {a['fps']:7.1f} {a['p95']:6.1f} {a['p99']:6.1f} {a['late']:6.1f} "
              f"{a['gpu']:5.0f} {a['cpu']:5.0f} {a['rendered']:10.1f} {a['encoded']:9.1f} {a['lost']:4.0f} {a['mbit']:6.1f}")
