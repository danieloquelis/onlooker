# Developing Onlooker

How to build, run and test on the real devices, and how to test without them.
Everything here was used during the spikes.

Values that belong to one person's machine and devices (serial numbers, device
identifiers, network addresses, the signing team) are not in this file. They
are in `CLAUDE.local.md` at the repository root, which is not committed. The
commands below use placeholders such as `<headset serial>`.

## Tools

| Tool | Version used |
|---|---|
| Unity | 6000.5.2f1, with Android build support (its NDK is r27c) |
| Meta XR Core SDK | 210.0.0 |
| MR Utility Kit | 209.0.0 |
| URP | 17.5.0 |
| Unity OpenXR plugin | 1.16.1 |
| Quest 3 system software | v210 (Android 14) |
| Xcode | 27.2 |
| iOS on the phone | 27.2.1 |
| xcodegen | 2.45 |
| CMake | 3.31 |
| Python | 3.14, for the spikes' scripts and analysis |
| ffmpeg | 9, for test videos and for looking at streams |

Use the newest Unity, 6000.5. Meta's project setup tool paired it with package
versions meant for Unity 6.0, which did not compile; the versions above are
the ones that do. They are set in `Packages/manifest.json`.

## Core

The portable library builds and tests on the Mac with nothing attached:

```sh
cmake -S core -B core/build
cmake --build core/build -j 8
ctest --test-dir core/build             # one entry per part; or:
core/build/onlooker_tests [group]       # every test, or one group, with names
core/build/onlooker_replay <session.jsonl> [--logged] [--period <seconds>]
```

`onlooker_replay` replays a session log through the aligner and prints each
fit, lock and check next to the live one. The tests find the spike captures
through `ONLOOKER_SPIKES`, which defaults to `spikes/`.

`onlooker_video_check` decodes a file of video packets on the Mac and says
how many frames decoded and how fast:

```sh
core/build/onlooker_video_check spikes/05-hardware-encode/Captures/headset-stream.olv
```

The encoder runs only on Android. To check it on the headset (nobody needs
to wear it), build the device tool, run it from the shell, and decode its
output on the Mac. `a` is the adb helper from `CLAUDE.local.md`:

```sh
cmake -S core -B core/build-android -DONLOOKER_TESTS=OFF -DONLOOKER_TOOLS=ON \
    -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-32
cmake --build core/build-android
a push core/build-android/onlooker_encode_check /data/local/tmp/
a shell /data/local/tmp/onlooker_encode_check /data/local/tmp/check.olv   # HEVC 1440x1080, 30 fps, 90 frames
a pull /data/local/tmp/check.olv /tmp/check.olv
a shell rm /data/local/tmp/onlooker_encode_check /data/local/tmp/check.olv   # leave the headset as found
core/build/onlooker_video_check /tmp/check.olv --pattern
```

The pass mark is in DESIGN.md, "Video". `--codec h264`, `--width`,
`--height`, `--fps`, `--mbps` and `--frames` change what is encoded.

Cross-builds, to check the library compiles for the devices:

```sh
NDK=/Applications/Unity/Hub/Editor/6000.5.2f1/PlaybackEngines/AndroidPlayer/NDK
cmake -S core -B core/build-android -DONLOOKER_TESTS=OFF \
    -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-32
cmake --build core/build-android

cmake -S core -B core/build-ios -G Xcode -DONLOOKER_TESTS=OFF \
    -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0 -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build core/build-ios --config Release -- -sdk iphoneos CODE_SIGNING_ALLOWED=NO
```

A run under the address and undefined-behaviour sanitizers:

```sh
cmake -S core -B core/build-asan -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all"
cmake --build core/build-asan -j 8 && core/build-asan/onlooker_tests
```

## Headset

A Unity project is built from the command line, with the editor closed:

```sh
UNITY=/Applications/Unity/Hub/Editor/6000.5.2f1/Unity.app/Contents/MacOS/Unity
cd <unity project>
"$UNITY" -batchmode -projectPath "$PWD" -buildTarget Android \
    -executeMethod <Class.Method> -logFile Logs/build.log
grep -E "error CS|<your marker>" Logs/build.log
```

The spike's build method prints `ONLOOKER_BUILD result=Succeeded` at the end;
do the same, so success can be read from the log. A build takes several
minutes. `spikes/05-hardware-encode/quest/Assets/Editor/SpikeSetup.cs` shows
project settings, scene set-up and the build in one file.

Install, start, stop, read the log:

```sh
adb -s <headset serial> install -r Builds/<name>.apk
adb -s <headset serial> shell am start -n <package>/com.unity3d.player.UnityPlayerGameActivity
adb -s <headset serial> shell am force-stop <package>
adb -s <headset serial> logcat -v time | grep <your tag>
```

Start options go on the `am start` line as intent extras, for example
`--es debug <address> --ez bench true --ei fps 24`. The spike reads `debug`
in `PhonePoseSpike.cs` (`DebugHost`) and the rest in `VideoPicture.cs`
(`Option`).

The system's own once-a-second line, tag `VrApi`, gives frames shown, late
frames (`Stale`), GPU and CPU use. `spikes/05-hardware-encode/bench.py` reads
it.

Files the app writes are under
`/sdcard/Android/data/<package>/files/`; fetch them with `adb pull`.

### Running with nobody wearing it

The headset sleeps when it is not worn. For a test on the desk, switch the
wear sensor off, and back on afterwards. The spikes used Meta's command line
tool:

```sh
metavr device proximity disable     # stays awake whether worn or not
metavr device proximity enable      # back to normal
metavr device proximity status
```

Meta's page on
[scriptable testing](https://developers.meta.com/vr/documentation/native/android/ts-scriptable-testing)
gives adb broadcasts for the same purpose (`com.oculus.vrpowermanager.prox_close`
and `prox_far`) and warns about screen burn-in and battery drain if the sensor
is left off. Always restore it: the user will put the headset on next.

If an app does not start and its log is silent, a system dialog is in the way.
Find and remove its task:

```sh
adb -s <headset serial> shell dumpsys activity activities | grep -o "GrantPermissionsActivity t[0-9]*"
adb -s <headset serial> shell am stack remove <task number>
```

Do not answer permission prompts for the user through adb. Granting access to
their room is their decision. A test run that does not need the room should
not ask for it: the spike skips the request when started with `--es debug`.

### The Unity package and its test app

The package is tested in an app that knows nothing about it: a project made
by Meta's own setup tool (the `metavr` tools, `metavr_unity_setup` with
`apply`), in `build/unity-test`, which git ignores. Meta's tool fetches a
project template whose Unity packages are too old for Unity 6000.5 and do
not compile (Input System 1.14, AI Navigation 2.0.9, Visual Scripting
1.9.7, and others); set them to the versions spike 5 uses, in
`Packages/manifest.json`, and run it again. Its scene step left no scene
behind in batch mode; the test app's setup makes one.

Then add the package by path and the test app's setup, and build:

```sh
cd build/unity-test
# in Packages/manifest.json: "dev.onlooker.unity": "file:../../../plugins/unity"
T=../../plugins/unity/TestApp~
mkdir -p Assets/Editor && cp $T/TestAppSetup.cs Assets/Editor/
cp $T/TestAppLoad.cs $T/TestAppHole.shader $T/TestAppTint.shader Assets/
plugins/unity/build_native.sh            # from the repository root, once
"$UNITY" -batchmode -nographics -projectPath "$PWD" \
    -executeMethod TestAppSetup.BuildBuiltin -logFile Logs/build.log
grep -E "TESTAPP|error CS|Onlooker:" Logs/build.log
```

`TestAppSetup.BuildBuiltin` builds the app on Unity's built-in pipeline, as
Meta's template has it. `TestAppSetup.BuildUrp` gives it a URP pipeline
asset of its own with the settings that could upset the package (HDR on,
post-processing on the wearer's camera, a full-screen renderer feature) and
builds that. `TestAppSetup.Build` keeps whatever the project has. Either
way the scene has two holes that show passthrough, one of each kind Meta
documents.

A build that has a material on URP's Lit shader takes about 25 minutes:
with the template's settings Unity enumerates some 36 billion variants of
it, on every build, not only the first. The test app's objects use URP's
Unlit shader for that reason. Meta's template assigns no render pipeline
asset, so the app renders with Unity's built-in pipeline even though URP is
installed; the test app's setup picks an unlit shader of whichever pipeline
is in use and logs it (`TESTAPP_PIPELINE`). The URP build's bench load is
on Simple Lit for the same reason.

A Unity build for Android stops the Mac's adb server. When it starts again
the headset asks the wearer to allow this computer once more, unless "Always
allow from this computer" was ticked the first time.

The package's log lines all start with `Onlooker:`. For a run with nobody
in the headset, start the test app against the stand-in phone; it asks for
no permission and reads no QR code:

```sh
core/build/onlooker_fake_phone --seconds 40 &
adb -s <headset serial> shell am start -n dev.onlooker.testapp/com.unity3d.player.UnityPlayerGameActivity \
    --es onlooker_debug <this computer's address>
adb -s <headset serial> logcat -s Unity | grep Onlooker:
```

To look at the picture the package sent, save the stream and take a frame
out of it (needs ffmpeg):

```sh
core/build/onlooker_fake_phone --seconds 40 --save <out>/stream.olv &
# start the test app as above, wait for the stand-in to finish
plugins/unity/TestApp~/frame.sh <out>/stream.olv <out>/frame 400
```

In a stand-in run the phone's view is 2 m from the floor under the head, at
1 m height, looking back at it; the test app's ring of cubes is round the
same point.

The package's bench (what it costs the app, DESIGN.md, "The extra view"):
two runs of a little over two minutes, the plain scene and spike 5's heavy
one, then the table. Override the wear sensor first and restore it after.
Keep the Mac awake: one that goes to sleep stalls the stand-in and adb
together, and the run reads as the app stopping.

```sh
T=plugins/unity/TestApp~
caffeinate -i $T/run_bench.sh <headset serial> <this computer's address> <out>/plain 0
caffeinate -i $T/run_bench.sh <headset serial> <this computer's address> <out>/heavy 1000
python3 $T/bench.py <out>/plain/logcat.txt <out>/heavy/logcat.txt
```

A fifth argument sets the display's refresh rate (72 if left out; `90`,
`120`), a sixth the run's length in seconds (130). Each stage is 10 s and
there are four (off, rendered, read back, encoded), so 170 s gives three
counted passes of each.

## Phone

```sh
cd <ios project>
xcodegen generate
xcodebuild -project <Name>.xcodeproj -scheme <Name> -configuration Debug \
    -destination "id=<phone identifier>" -derivedDataPath build \
    DEVELOPMENT_TEAM=<team> -allowProvisioningUpdates build
xcrun devicectl device install app --device <phone identifier> \
    build/Build/Products/Debug-iphoneos/<Name>.app
xcrun devicectl device process launch --console --terminate-existing \
    --device <phone identifier> <bundle id>
```

`--console` shows the app's `print` output. The phone must be unlocked.

Files the app writes to its Documents folder:

```sh
xcrun devicectl device copy from --device <phone identifier> \
    --domain-type appDataContainer --domain-identifier <bundle id> \
    --source Documents --destination <folder>
```

The Xcode project is generated from `project.yml` and is not committed.

### The iPhone app

In `apps/ios`. The core goes in as an XCFramework, built by a script; the
rest is a Swift package (`OnlookerKit`) and the app.

```sh
cd apps/ios
scripts/build_core.sh            # the core for phone, simulator and Mac, about 15 s
(cd OnlookerKit && swift test)   # on the Mac, no devices: 19 tests, about 5 s
xcodegen generate
xcodebuild -project Onlooker.xcodeproj -scheme Onlooker -configuration Debug \
    -destination "id=<phone identifier>" -derivedDataPath build \
    DEVELOPMENT_TEAM=<team> -allowProvisioningUpdates build
xcrun devicectl device install app --device <phone identifier> \
    build/Build/Products/Debug-iphoneos/Onlooker.app
```

The app's own tests (permissions, where onboarding resumes) run in a
simulator, with the system's answers made up:

```sh
xcrun simctl privacy "iPhone 17 Pro" grant photos-add dev.onlooker.app
xcodebuild test -project Onlooker.xcodeproj -scheme Onlooker \
    -destination "platform=iOS Simulator,name=iPhone 17 Pro"
```

The first line lets the saving-to-Photos test run: a test cannot answer the
system's prompt, and without the grant that test is skipped.

Bundle `dev.onlooker.app`. Run `scripts/build_core.sh` again after any change
to `core/`. The tests include a whole session over loopback: a made-up
camera, the recorded headset stream, pictures shown, a recording that plays.

The app logs with `os.Logger`, subsystem `dev.onlooker.app`. To watch them,
open Console on the Mac with the phone selected and filter on that
subsystem.

After a change to the glyphs in `mockups/gen/lineicon.py`, run
`python3 scripts/make_glyphs.py`. The app icon is `swift scripts/make_app_icon.swift`.

The simulator has no camera to track and its models have no profile, so on
its own it stops at the first screens. Debug builds take `-demo <screen>`,
which opens one screen with made-up state and the iPhone 15 Pro's figures:
`welcome`, `permissions`, `refused`, `unsupported`, `pair`, `pairCantSee`,
`camera`, `photo`, `recording`, `lostPlace`, `library`, `settings`. A made-up
camera picture goes through the real display layer, so the blur and the
layout are what the phone shows.

```sh
xcrun simctl launch --terminate-running-process <simulator> dev.onlooker.app -demo camera
xcrun simctl io <simulator> screenshot camera.png
```

## Testing without the other device

Most work can be checked with one device, or none.

| To test | Use | Needs |
|---|---|---|
| Clock, pose history, alignment, protocol | `ctest` and `onlooker_replay` on the Mac ("Core" above) | Nothing |
| The decoder | `spikes/05-hardware-encode/Captures/headset-stream.olv` on the Mac | Nothing |
| The headset side | A stand-in phone on the Mac | Headset on the desk |
| The phone side | A stand-in headset on the Mac | Phone |
| Cost on the headset | The bench | Headset on the desk |
| The picture | A real take | Both devices and the user |

The stand-ins are built with the core (`cmake --build core/build`), on the
core's link:

```sh
# Phone stand-in: answers hellos and pings, sends a fixed pose 30 times a
# second, receives the video and decodes it, prints rates and ages.
core/build/onlooker_fake_phone [--seconds n] [--save stream.olv]
# then start the headset app with:  --es debug <this computer's address>

# Headset stand-in: says hello, pings, and answers each key pose with the
# next packet of a recorded stream, stamped with the pose's time.
core/build/onlooker_fake_headset <phone address> spikes/05-hardware-encode/Captures/headset-stream.olv [--seconds n]

# The two against each other on this Mac:
core/build/onlooker_fake_phone --seconds 24 &
core/build/onlooker_fake_headset 127.0.0.1 spikes/05-hardware-encode/Captures/headset-stream.olv --seconds 20
```

Both print a summary at the end. `--control` and `--video` change the ports.
The spike's Python stand-ins in `spikes/05-hardware-encode/` are what these
replace.

The bench, from that spike (about 3.5 minutes):

```sh
cd spikes/05-hardware-encode
./run_bench.sh <headset serial> <this computer's address> <out folder> 200
python3 bench.py <out folder>/logcat.txt
```

Started with `--es debug`, the spike headset app connects straight to the
stand-in with a made-up alignment, so no QR and no wearer are needed. Build
the same door into the package, for development builds only.

Keep the phone unlocked with the app in front. Seen once (2026-12-07): the
video connection to the phone app opened, but no control datagram got an
answer. The likeliest cause, not yet confirmed, is a locked phone or the
app in the background. A Guardian dialog on the
headset blocks an app from starting; the headset's log says so
(`Launch is blocked because: a Guardian dialog is currently showing`). It
is the wearer's to clear.

Only one stand-in can hold the ports. If a run produces nothing, look for a
stand-in left over from the run before.

## A real take

Needs the user: someone has to wear the headset. Ask for one take and say
exactly what to do in it. What has worked:

1. Headset on, start the app. Answer the spatial data prompt if it appears.
2. Start the phone app.
3. Hold the phone still with its screen towards the headset until both say
   paired. About 5 s.
4. Film for a minute or two. Move a hand and the head quickly at some point.
5. For a measurement of the alignment: at the end, somewhere else in the
   room, turn the screen back to the headset for a few seconds.

Then pull the headset's log and the phone's recording and look at both. Take
frames out of the recording and look at them: fast movement (does content lag
the camera image?), the last position (is content still on its spots?).

Batch the questions. Each take costs the user a few minutes; a run on the desk
costs nothing.

## Captures

Logs, stills and contact sheets from a run go in the spike's or the
component's `Captures/` folder and are committed. Videos are not (they are
large, and ignored by git). Stills from takes show the user and their room.
Whether those stay is the user's decision, to be made before the repository
is first pushed anywhere public.
