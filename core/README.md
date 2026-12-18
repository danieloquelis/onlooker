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
- **Where the code sits on the phone is the phone's to state**: `lever`,
  and later a rotation (PROTOCOL.md, "Open").

A port to another headset writes an adapter and measures a profile. It does
not change this library. The design has the details, under "Alignment" and
"The Quest adapter".

How it works is in [the design](../docs/DESIGN.md), what is open in
[the roadmap](../docs/ROADMAP.md), the wire format in
[the protocol](../docs/PROTOCOL.md).

## Parts

| Part | File | State |
|---|---|---|
| Clock sync | `src/clock.*` | Built, unit tested |
| Pose history | `src/pose_history.*` | Built, unit tested |
| Alignment maths | `src/alignment.*` | Built, unit tested |
| Pairing and alignment on the headset | `src/aligner.*` | Built; replays the recorded sessions to their live values |
| Which frame to draw a picture in, and the phone's turn since its pose | `src/picture.*` | Built, unit tested, in takes |
| Head motion | `src/head_motion.*` | Built, unit tested |
| Pairing URL, control messages, video header | `src/protocol.cpp` | Built, unit tested |
| Sound: its clock, the track, the mix of two sources | `src/sound.*` | Built, unit tested, in takes |
| The limits that depend on the headset's QR tracker | `src/profile.hpp` | Quest 3 measured; no other |
| Every other measured threshold, with its source | `src/tuning.hpp` | |
| Packed frame layout, stream units | `src/video/packed.*`, `src/video/annexb.*` | Built, unit tested |
| Video decoder, Apple (VideoToolbox) | `src/video/apple/` | Built; on the Mac and the iPhone |
| Video encoder, Android (AMediaCodec) | `src/video/android/` | Built; on the Quest 3 |
| Video decoder, Android (AMediaCodec) | `src/video/android/` | Built; the decoder's tests pass on a Galaxy S24 |
| The link (UDP control, TCP video), both sides, encrypted; lost, `bye`, coming back after a restart; what the phone shows | `src/link/`, `src/link_api.cpp` | Built, unit tested, on the devices |
| The depth rule and the distances' levels | `src/video/packed.*`, `src/tuning.hpp` | Built, unit tested, in takes |

The library builds for the Mac, iOS 17 and later, and Android arm64 (the
NDK Unity ships, r27c).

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
src/link/                     the link: sockets, the encryption, the headset's side, the phone's side
tests/                        unit tests, a small test runner, the log replay, a synthetic video pattern
tests/data/                   two session logs and a headset stream recorded on the devices, for the tests
third_party/monocypher/       Monocypher 4.0.2, the link's own cipher (BSD or CC0)
tools/replay_main.cpp         onlooker_replay: a log through the aligner, compared with the live run
tools/video_check.cpp         onlooker_video_check: a file of video packets through the decoder
tools/encode_check.cpp        onlooker_encode_check: on an Android device, synthetic frames through the encoder
tools/fake_phone.cpp          onlooker_fake_phone: stands in for the phone, to test a headset
tools/fake_headset.cpp        onlooker_fake_headset: stands in for the headset, to test a phone
```

One piece of third-party code: Monocypher, two C files, in `third_party/`.
Nothing is fetched at build time.
