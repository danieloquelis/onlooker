# core

The portable C++17 library behind every Onlooker plugin and app. Wrappers see
only its plain C API, [`include/onlooker/onlooker.h`](include/onlooker/onlooker.h),
so Unity, Unreal, Swift and Kotlin can all bind to it.

What to build is in [the design](../docs/DESIGN.md), the steps in
[the plan](../docs/PLAN.md), the wire format in
[the protocol](../docs/PROTOCOL.md).

## State

Step 1 of the first release is done: the portable part.

| Part | File | State |
|---|---|---|
| Clock sync | `src/clock.*` | Built, unit tested |
| Pose history | `src/pose_history.*` | Built, unit tested |
| Alignment maths | `src/alignment.*` | Built, unit tested |
| Pairing and alignment on the headset | `src/aligner.*` | Built; replays the spike logs to their live values |
| Head motion | `src/head_motion.*` | Built, unit tested |
| Pairing URL, control messages, video header | `src/protocol.cpp` | Built, unit tested; the header read on the real headset's stream |
| Every measured threshold, with its source | `src/tuning.hpp` | |
| Video encoder and decoder | | Step 2 |
| The link (UDP, TCP), session state | | Step 3 |

Nothing has run on a headset or a phone yet. The library cross-builds for
Android arm64 (Unity's NDK r27c) and iOS 17.

## Building and testing

```sh
cmake -S core -B core/build
cmake --build core/build -j 8
ctest --test-dir core/build
core/build/onlooker_replay spikes/05-hardware-encode/Captures/take1.jsonl
```

More, including the cross-builds, in
[DEVELOPING.md](../docs/DEVELOPING.md#core).

## Layout

```
include/onlooker/onlooker.h   the C API: the only public header
src/                          the library
tests/                        unit tests, a small test runner, the log replay
tools/replay_main.cpp         onlooker_replay: a log through the aligner, compared with the live run
```

No third-party code, in the library or the tests.
