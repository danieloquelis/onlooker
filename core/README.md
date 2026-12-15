# core

The portable C++17 library behind every Onlooker plugin and app. Wrappers see
only its plain C API, [`include/onlooker/onlooker.h`](include/onlooker/onlooker.h),
so Unity, Unreal, Swift and Kotlin can all bind to it.

## No engine, no device

The core is the part every port shares, so it knows nothing about Unity,
Meta or the iPhone:

- **One convention**, inside and at the C API: right-handed, y up, metres, a
  camera looking along -z. It is OpenXR's and ARKit's, and what the wire
  carries. A left-handed engine (Unity, Unreal) converts in its wrapper.
- **A QR reading is what it means**, not where it came from: a centre, a
  width, and a rotation and a capture time if the headset's tracker gives
  them. The code's axes are fixed by the core (x right, y top, z out of the
  face); each headset adapter turns its tracker's axes into them.
- **What depends on the headset's tracker is a profile** given when an
  aligner is made, not a constant: how exact, how late, how spoiled by head
  movement. The Quest 3's is the only one measured.
- **Where the code sits on the phone is the phone's to state**: `lever` and,
  from protocol version 1, a rotation.

A port to another headset writes an adapter and measures a profile. It does
not change this library. The design has the details, under "Alignment" and
"The Quest adapter".

What to build is in [the design](../docs/DESIGN.md), the steps in
[the plan](../docs/PLAN.md), the wire format in
[the protocol](../docs/PROTOCOL.md).

## State

Steps 1 and 2 of the first release are done: the portable part, and video.
The decoder passes its check on the Mac, the encoder on the Quest 3. Step 3,
the link and the stand-ins: the two stand-ins talk to each other on the Mac,
and each talks to the spike 5 app on the real other device. Against the
headset app, video came at about 25 frames a second, short of the 29 marked
(the known stand-in effect; docs/DESIGN.md, "Link").

| Part | File | State |
|---|---|---|
| Clock sync | `src/clock.*` | Built, unit tested |
| Pose history | `src/pose_history.*` | Built, unit tested |
| Alignment maths | `src/alignment.*` | Built, unit tested |
| Pairing and alignment on the headset | `src/aligner.*` | Built; replays the spike logs to their live values |
| Head motion | `src/head_motion.*` | Built, unit tested |
| Pairing URL, control messages, video header | `src/protocol.cpp` | Built, unit tested; the header read on the real headset's stream |
| The limits that depend on the headset's QR tracker | `src/profile.hpp` | Quest 3 measured; no other |
| Every other measured threshold, with its source | `src/tuning.hpp` | |
| Packed frame layout, stream units | `src/video/packed.*`, `src/video/annexb.*` | Built, unit tested |
| Video decoder, Apple (VideoToolbox) | `src/video/apple/` | Built; decodes all 90 frames of the real headset's stream on the Mac |
| Video encoder, Android (AMediaCodec) | `src/video/android/` | Built; on the Quest 3, 90 synthetic frames encode and decode on the Mac at 51.9 dB or better |
| The link (UDP control, TCP video), both sides | `src/link/` | Built, unit tested; the stand-ins talk to each other on the Mac |
| Session state | | Proposed; `lost` comes with protocol version 1 (step 7) |

The encoder has run on the headset; nothing has run on a phone yet. The library cross-builds for
Android arm64 (Unity's NDK r27c) and iOS 17.

## Building and testing

```sh
cmake -S core -B core/build
cmake --build core/build -j 8
ctest --test-dir core/build
core/build/onlooker_replay core/tests/data/take1.jsonl
core/build/onlooker_video_check core/tests/data/headset-stream.olv
core/build/onlooker_fake_phone --seconds 24 &
core/build/onlooker_fake_headset 127.0.0.1 core/tests/data/headset-stream.olv
```

More, including the cross-builds, in
[DEVELOPING.md](../docs/DEVELOPING.md#core).

## Layout

```
include/onlooker/onlooker.h   the C API: the only public header
src/                          the library
src/video/                    packed frame, stream units, the encoder and decoder interfaces
src/video/apple/, android/    one backend each, compiled only for its OS
src/link/                     the link: sockets, the headset's side, the phone's side
tests/                        unit tests, a small test runner, the log replay, a synthetic video pattern
tests/data/                   two session logs and a headset stream the spikes recorded, for the tests
tools/replay_main.cpp         onlooker_replay: a log through the aligner, compared with the live run
tools/video_check.cpp         onlooker_video_check: a file of video packets through the decoder
tools/encode_check.cpp        onlooker_encode_check: on an Android device, synthetic frames through the encoder
tools/fake_phone.cpp          onlooker_fake_phone: stands in for the phone, to test a headset
tools/fake_headset.cpp        onlooker_fake_headset: stands in for the headset, to test a phone
```

No third-party code, in the library or the tests.
