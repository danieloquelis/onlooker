# Developing Onlooker

How to build, run and test on the real devices, and how to test without them.
Everything here has been used on the real devices.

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
| Python | 3.14, for the bench's script |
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
fit, lock and check next to the live one. The tests read three recordings
made on the real devices, kept in `core/tests/data/`
(`ONLOOKER_TEST_DATA`).

`onlooker_video_check` decodes a file of video packets on the Mac and says
how many frames decoded and how fast:

```sh
core/build/onlooker_video_check core/tests/data/headset-stream.olv
```

The decoder also runs on Android. To test it on a phone, build the tests for
the device with the recordings' place on it, push both, and run them from
the shell:

```sh
cmake -S core -B core/build-android-tests -DONLOOKER_TESTS=ON \
    -DONLOOKER_TEST_DATA=/data/local/tmp/onlooker/data \
    -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static
cmake --build core/build-android-tests
adb shell mkdir -p /data/local/tmp/onlooker/data
adb push core/build-android-tests/onlooker_tests core/build-android-tests/onlooker_video_check /data/local/tmp/onlooker/
adb push core/tests/data/. /data/local/tmp/onlooker/data/
adb shell "cd /data/local/tmp/onlooker && chmod 755 onlooker_tests onlooker_video_check && ./onlooker_tests decoder && ./onlooker_video_check data/headset-stream.olv"
adb shell rm -rf /data/local/tmp/onlooker     # leave the phone as found
```

In Git Bash on Windows, set `MSYS_NO_PATHCONV=1` first: without it the
shell rewrites `/data/...` into a Windows path, in the build and in adb.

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

The depth experiment (DESIGN.md, "Depth") uses the same two tools.
`--depth blue` on both puts a known scene of distances in the frames and
compares what comes out, in video levels. For a stream the Unity package
made with distances on, `onlooker_video_check <stream.olv> --distances`
says what distances it carries and whether they sit where the alpha says
content is.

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

The core's own cipher is a build option, `ONLOOKER_BUILTIN_CIPHER`, on
unless turned off. Off, the library holds no encryption code, and every
link must be handed a cipher (`onlooker_cipher` in the header; PROTOCOL.md,
"Keys and the cipher"). The iPhone's library is built that way
(`apps/ios/scripts/build_core.sh`, which stops if Monocypher is still in
it): the app hands its links Apple's.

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

The test app's build method prints `TESTAPP_BUILD result=Succeeded` at the
end; do the same, so success can be read from the log. A build takes several
minutes. `plugins/unity/TestApp~/TestAppSetup.cs` shows project settings,
scene set-up and the build in one file.

Install, start, stop, read the log:

```sh
adb -s <headset serial> install -r Builds/<name>.apk
adb -s <headset serial> shell am start -n <package>/com.unity3d.player.UnityPlayerGameActivity
adb -s <headset serial> shell am force-stop <package>
adb -s <headset serial> logcat -v time | grep <your tag>
```

Start options go on the `am start` line as intent extras, for example
`--es onlooker_debug <address> --es onlooker_bench on`. The package reads
its own in `Runtime/Session.cs` (`StartOption`); the test app's start with
`testapp_`.

The system's own once-a-second line, tag `VrApi`, gives frames shown, late
frames (`Stale`), GPU and CPU use. `plugins/unity/TestApp~/bench.py` reads
it.

Files the app writes are under
`/sdcard/Android/data/<package>/files/`; fetch them with `adb pull`.

### Running with nobody wearing it

The headset sleeps when it is not worn. For a test on the desk, switch the
wear sensor off, and back on afterwards. Meta's command line tool does it:

```sh
metavr device proximity disable     # stays awake whether worn or not
metavr device proximity enable      # back to normal
metavr device proximity status
```

Meta's page on
[scriptable testing](https://developers.meta.com/vr/documentation/native/android/ts-scriptable-testing)
gives adb broadcasts for the same purpose (`com.oculus.vrpowermanager.prox_close`
and `prox_far`) and warns about screen burn-in and battery drain if the sensor
is left off. Always restore it: someone will put the headset on next.

If an app does not start and its log is silent, a system dialog is in the way.
Find and remove its task:

```sh
adb -s <headset serial> shell dumpsys activity activities | grep -o "GrantPermissionsActivity t[0-9]*"
adb -s <headset serial> shell am stack remove <task number>
```

Do not answer permission prompts for the wearer through adb. Granting access
to their room is their decision. A test run that does not need the room should
not ask for it: the package skips the request when started with
`--es onlooker_debug <address>`.

### The Unity package and its test app

The package is tested in an app that knows nothing about it: a project made
by Meta's own setup tool (the `metavr` tools, `metavr_unity_setup` with
`apply`), in `build/unity-test`, which git ignores. Meta's tool fetches a
project template whose Unity packages are too old for Unity 6000.5 and do
not compile (Input System 1.14, AI Navigation 2.0.9, Visual Scripting
1.9.7, and others); set them in `Packages/manifest.json` to versions that
do (Input System 1.19.0, AI Navigation 2.0.13, Visual Scripting 1.9.11,
Timeline 1.8.12, uGUI 2.5.0, Test Framework 1.7.0 work), and run it again. Its scene step left no scene
behind in batch mode; the test app's setup makes one.

Then add the package by path and the test app's setup, and build:

```sh
cd build/unity-test
# in Packages/manifest.json: "dev.onlooker.unity": "file:../../../plugins/unity"
T=../../plugins/unity/TestApp~
mkdir -p Assets/Editor && cp $T/TestAppSetup.cs Assets/Editor/
cp $T/TestAppLoad.cs $T/TestAppHole.shader $T/TestAppTint.shader $T/TestAppVeil.shader Assets/
cp $T/TestAppGrab.cs $T/TestAppWhere.cs Assets/     # optional, see below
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

Two more files can be copied into `Assets`. Each starts itself; nothing in
the scene refers to them.

- `TestAppGrab.cs` moves the content with the controllers. Squeeze a grip
  or a trigger within 20 cm of a cube or the ball and it follows the
  controller. A or X brings all the content to the wearer: its middle
  under the head, turned the way the head looks, and as high as suits the
  head's height, whatever the headset takes the floor to be. Move things
  before pairing or one at a time after it; A or X after pairing moves
  everything the phone is filming.
- `TestAppWhere.cs` writes `content-<time>.jsonl` beside the take log, once
  a second from the moment a phone has paired: every cube, the ball and the
  head, in the frame of the package's room anchor, in Unity's axes (the
  core's with z flipped). A take's video can then be checked against it:
  where a cube should be in the phone's picture, and how far it is from the
  lens.

`TestAppMixed.Build` builds a second scene instead, for takes with a
wearer: what a real mixed reality app has, made only of Meta's
parts. Interaction SDK's rig draws the wearer's hands and gives rays, poke,
grab and distance grab; Meta's sample props (chess piece, key, doll) and
six physics cubes fall onto the table nearest the wearer, found by MRUK
from the headset's room scan; one dialog from Meta's UI set, whose first
button drops the things again. Grabs, releases, knocks, the buttons and the
drop play Interaction SDK's sample sounds. It needs Interaction SDK in the
test project, TextMesh Pro's resources (the dialog's text; without them
every frame throws), and three more files copied:

```sh
# in Packages/manifest.json: "com.meta.xr.sdk.interaction.ovr": "210.0.0"
# once per project; ImportPackage from a script does nothing in batch mode
"$UNITY" -batchmode -nographics -projectPath "$PWD" -quit \
    -importPackage "$(ls -d Library/PackageCache/com.unity.ugui@*)/Package Resources/TMP Essential Resources.unitypackage"
cp $T/TestAppMixed.cs Assets/Editor/ && cp $T/TestAppRoom.cs $T/TestAppSounds.cs $T/TestAppAudioProbe.cs Assets/
"$UNITY" -batchmode -nographics -projectPath "$PWD" \
    -executeMethod TestAppMixed.Build -logFile Logs/mixed.log
grep -E "TESTAPP|error CS|Onlooker:" Logs/mixed.log
```

On first start the app asks for spatial data (the room's scan); the wearer
answers. Without a scan, or refused, a table of the scene's own stands in
front of the wearer after 20 s. Hand tracking must be on in the headset's
settings. The other builds leave hands and the room off, as before, so the
bench is unchanged. The app's log lines start with `TESTAPP`.

`TestAppAudioProbe.cs` is an experiment, not part of the package (DESIGN.md,
"Sound"). Started with `--es onlooker_audio_probe on`, the app plays a short
tone once a second and logs, in lines that begin `AUDIOPROBE`, what a tap on
the audio listener is handed: the format, the level, the time between
blocks, and where the tone began against the time it was set for. The
package's own tap goes on working beside it, so the tone is also a sound to
look for in a recording.

A build that has a material on URP's Lit shader takes about 25 minutes:
with the template's settings Unity enumerates some 36 billion variants of
it, on every build, not only the first. The test app's objects use URP's
Unlit shader for that reason. Meta's template assigns no render pipeline
asset, so the app renders with Unity's built-in pipeline even though URP is
installed; the test app's setup picks an unlit shader of whichever pipeline
is in use and logs it (`TESTAPP_PIPELINE`). The URP build's bench load is
on Simple Lit for the same reason.

Meta's own assets reach URP Lit too, by shaders that borrow its passes
(`UsePass`): Meta/Lit on the controller models, MRUKLit on the sample rooms
inside MRUK's prefab. One of them in the mixed scene means billions of
shader variants and a build of over an hour. The mixed scene's setup loads the room
from the device only, swaps those materials for Standard copies, and stops
before the long part of the build if anything in the scene still reaches
URP Lit (`TESTAPP_MIXED nothing in the scene reaches URP Lit`). Built so,
the whole build takes a few minutes.
The three errors Unity counts at the end are IL2CPP notes about TextMesh
Pro, not failures.

A Unity build for Android stops the Mac's adb server. When it starts again
the headset asks the wearer to allow this computer once more, unless "Always
allow from this computer" was ticked the first time.

Distances (PROTOCOL.md, "Distances"): the package puts them in its
pictures when the phone asks. The stand-in asks with `--depth`, and says
how many frames said they carry them. `--es onlooker_depth on` at the test
app's start turns them on whatever the phone says. The package logs
`distances on` and where it reads them. Then
`core/build/onlooker_video_check <stream.olv> --distances` on the saved
stream says what they are and whether they sit on the content.

The wearer's place (PROTOCOL.md, "The wearer's place"): the package says
where the wearer's head is with each picture when the phone asks. The
stand-in phone asks with `--wearer`, and says how many places came, how
many frames had theirs, and how far the head was. The package logs `the
wearer's place: sent with each picture`. The stand-in headset answers a
phone that asks with a head 1.5 m in front of the lens, so the Android
app's people in front of content (apps/android/README.md) can be tried
with nobody in a headset.

The headset's drawn hands (PROTOCOL.md, `noh`): the package leaves them
out of its pictures when the phone asks. The stand-in asks with
`--no-hands`. With nobody in the headset there are no hands, so
`--es testapp_hands 8` at the plain test app's start makes stand-ins: 8
spheres in a ring above the cubes, under one object with Meta's
OVRMeshRenderer. The package logs `drawn hands left out of the picture`
with how many drawn things it found, and `drawn hands in the picture
again`. A screenshot of the headset's display during the run shows what
the wearer still sees.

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

The package's bench (what it costs the app, DESIGN.md, "What it does each frame"):
two runs of a little over two minutes, the plain scene and the heavy one
(1,000 lit spheres), then the table. Override the wear sensor first and restore it after.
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

### Releasing the Unity package

Developers add the package by a Git URL, so the repository must hold the
core library it loads, and main keeps no binaries (`*.so` is ignored).
`.github/workflows/release.yml` makes a release: it builds the core with
the NDK Unity ships (r27c), packs the package without what only its own
development needs (`plugins/unity/pack_release.sh`: no `TestApp~`, no build
scripts), and commits that to the `upm` branch, tagged `upm/v<version>`.
Then it makes a GitHub Release for the tag, with the install address and
the changes since the last tag.

The version is written in one place: the `v<major>.<minor>.<patch>` tag.
Nothing in the repository is changed by hand for a release.

- The core takes it from git when it is configured (`git describe`), and
  `onlooker_version()` returns it. A build after the tag says how far past
  it it is (`0.2.0-3-gabc1234`), with `-dirty` for uncommitted changes.
  `-DONLOOKER_VERSION=<version>` sets it for a build outside the repository.
- `plugins/unity/package.json` says `0.0.0-dev` on main. The packing step
  writes the tag's version into the released copy, and stops if the library
  was not built at that version.
- The docs give `https://github.com/danieloquelis/onlooker.git#upm`, the
  branch that always holds the newest release. Unity locks the commit it
  fetched in the project's `packages-lock.json`.
- The README's version badge reads the newest `v` tag.
- The AI plugin (`ai/onlooker`) has no version: each commit on main is an
  update.

To release, on GitHub: Actions > release > Run workflow, on `main`, and
choose which part of the version goes up (patch, minor or major). It tags
the next version after the newest `v` tag. Pushing a tag by hand does the
same:

```sh
git tag v<version> && git push origin v<version>
```

The package's version and the iPhone app's are not tied: each moves on its
own. What both sides must share is the protocol version (`v`, PROTOCOL.md,
"Version 2"); a change to it needs a new package and a new app together.

To try a release before tagging, pack it into a local bare repository
shaped like the `upm` branch and add it with
`git+file:///<path>/upm.git#upm/v<version>` (DESIGN.md, "In someone else's
app").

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
(cd OnlookerKit && swift test)   # on the Mac, no devices: 63 tests, about 45 s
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
system's prompt, and without the grant that test is skipped. With two
simulators of that name (one for each iOS installed), xcodebuild refuses to
choose: add `,OS=<version>` to the destination.

To try what the app does when the phone slows its camera, start it with
the camera held at 30 frames a second (for that run only):

```sh
xcrun devicectl device process launch --terminate-existing \
    --device <phone identifier> -- dev.onlooker.app -cameraFramesASecond 30
```

The `--` matters: without it devicectl takes the app's option for its own
(it reads `-cameraFramesASecond 30` as its `-t 30` and starts the app
plain).

The phone's log should then show 30 camera frames and 30 key frames a
second in `counts`.

To log what the camera gives for depth without using it, start the app
asking the camera for the person mask (`people`), the scene's depth (`scene`) or
`both`, for that run only:

```sh
xcrun devicectl device process launch --terminate-existing \
    --device <phone identifier> -- dev.onlooker.app -cameraExtras both
```

The log then has a `depth` line a second.

When a person is drawn in front of content is a choice in the app's
Settings, "People in front", under Picture. It is kept between
starts and read when the camera starts, so the app is closed and opened
again after a change. `-realInFront never`, `people` or `depth` at launch
sets it for that run only: the next plain start goes back to the setting.

- Never: content is in front of everything.
- Always (`people`): people in the camera image are in front of all
  content, by the person mask.
- By depth (`depth`): depth decides (PROTOCOL.md, "Distances"). The app
  asks the camera for the person mask and the scene's depth, asks the
  headset for its content's distances, and shows a person in front of
  content only where the phone measures them nearer.

With By depth, Settings also offers "Nearer by more than": the rule's
margin, 2 or 5 cm in place of the core's 10 (DESIGN.md, "Depth"). `-depthMargin 2` at launch
does the same for one run. The log then has a `rule` line a second: at
the places the mask calls a person (`people`), where the phone has a
depth (`measured`) and the content a distance (`withContent`), the
medians of both in metres (`real`, `content`) and how much farther the
content is than the person, at 5 to 95 in 100 (`behind5` to `behind95`).

The same line checks the picture against the count. `front` is the
places where the rule shows a person in front, counted on the processor;
`shown` is the same read back from the images Core Image made the picture
of. `frontAnywhere` and `shownAnywhere` leave the mask out; `meanReal`
with `seenReal`, and `meanLevel` with `seenLevel`, are the rule's two
inputs both ways. Each pair must agree but for edges (a few in 100).
`noRule` says why if the rule could not be worked out: the picture is
then as without depth. This needs no wearer: play a stream saved with
distances to the phone with the stand-in headset,
`core/build/onlooker_fake_headset <phone address> <stream.olv>`
(found the iPhone's padded rows, DESIGN.md, "Depth").

"Headset's hands" in Settings (Hidden unless chosen) says whether the
video has the hands the headset draws for its wearer. It takes effect
while connected: the log has a `hands` line each time it changes, and the
`start` line says `hands`.

The log's `start` line says `peopleInFront`, `depth`, `margin` and `ramp`. Each `picture`
line says `people`, and `depth` true once frames with distances come and
the camera image has a depth map. Check those before judging a take.

Where the app's processor time goes, from the Mac, without stopping the
app (it must be open and in front on the phone):

```sh
xcrun xctrace record --template 'Time Profiler' --device <phone identifier> \
    --attach Onlooker --time-limit 30s --output <out>.trace
xcrun xctrace export --input <out>.trace \
    --xpath '/trace-toc/run[@number="1"]/data/table[@schema="time-profile"]' > <out>.xml
```

Each row of the XML is one sample, a millisecond of one thread, with its
thread and its stack. The app's own threads have names (`dev.onlooker.*`);
the core's link thread has none and shows `PhoneLink::run` in its stack.
The system's own functions come as addresses.

`picturesArriveAndRecord` goes by the Mac's own timing and can fail on the
first run after a build, or under load. Run it again before believing it.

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
`camera`, `photo`, `recording`, `lostPlace`, `library`, `settings`, and one
for each stage of coming back (PROTOCOL.md, "What the phone shows"):
`findingRoom`, `headsetAway`, `notLinedUp`, `connecting`; and two for a
headset whose package is too old, over the code and over another banner:
`pairNeedsUpdate`, `needsUpdate`. A made-up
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
| The decoder | `core/tests/data/headset-stream.olv` on the Mac, or on an Android phone from the shell | Nothing, or the phone |
| The headset side | A stand-in phone on the Mac | Headset on the desk |
| The phone side | A stand-in headset on the Mac | Phone |
| Cost on the headset | The bench | Headset on the desk |
| The picture | A real take | Both devices and a wearer |

The stand-ins are built with the core (`cmake --build core/build`), on the
core's link:

```sh
# Phone stand-in: answers hellos and pings, sends a fixed pose 30 times a
# second, receives the video and decodes it, prints rates and ages.
# --camera-delay: each pose is of a camera image taken that many ms before
# it is sent, as a real phone's is (41 ms on the iPhone 15 Pro).
# It asks for the app's sound and judges its times; --no-sound: it does not
# ask, as an older phone. --save-sound: the sound as a recorder would write
# it, to listen to. --beeps: look for the stand-in headset's beeps.
core/build/onlooker_fake_phone [--seconds n] [--camera-delay ms] [--save stream.olv]
                               [--no-sound] [--save-sound sound.wav] [--beeps]
# then start the headset app with:  --es onlooker_debug <this computer's address>

# Headset stand-in: says hello, pings, and makes up frames (--hz, 72 a
# second) that are shown --lead ms after they are drawn (40). It asks the
# core which frame to draw each picture in, as the Unity package does, and
# sends the next packet of a recorded stream as that picture.
# --sound: it also makes sound in blocks as the Quest 3 does, a beep at each
# whole second of the phone's clock.
core/build/onlooker_fake_headset <phone address> core/tests/data/headset-stream.olv [--seconds n] [--hz n] [--lead ms] [--sound]

# The two against each other on this Mac:
core/build/onlooker_fake_phone --seconds 24 --camera-delay 41 --beeps &
core/build/onlooker_fake_headset 127.0.0.1 core/tests/data/headset-stream.olv --seconds 20 --sound
```

Both print a summary at the end. `--control` and `--video` change the ports.

The link is encrypted with the QR's key (PROTOCOL.md, "Version 2"). The
stand-ins and the package's test run (`--es onlooker_debug`) share a fixed
key, `ONLOOKER_STAND_IN_KEY` in the core's header; `--key` gives the
stand-ins another. The iPhone app makes its own key and keeps it; started
with `-standInKey YES` it uses the stand-ins' key for that run instead,
and keeps nothing:

```sh
xcrun devicectl device process launch --terminate-existing \
    --device <phone identifier> -- dev.onlooker.app -standInKey YES
```
The phone stand-in's summary judges the pictures' times (PROTOCOL.md, "The
timestamp and the pose age"): how far each picture's moment is from its key
image, key images that got two pictures or none, and whether each picture
names a pose the stand-in sent. Each picture should be within half a
headset frame of its key image, none with two, none without. It judges the
sound too (PROTOCOL.md, "Sound"): how far each packet's stamp is from the
count of samples, breaks, and where the beeps start.

The headset stand-in also runs against the app on the phone: start the app
with `-takeLog YES`, leave it in front and unlocked, and give the phone's
address. The phone's take log then says what the app did with each picture
(below).

Started with `--es onlooker_debug <address>`, the package connects straight
to the stand-in phone with the stand-ins' key and a made-up alignment, so no
QR and no wearer are needed. The bench (above) runs that way.

Keep the phone unlocked with the app in front: iOS takes a background
app's sockets. A Guardian dialog on the
headset blocks an app from starting; the headset's log says so
(`Launch is blocked because: a Guardian dialog is currently showing`). It
is the wearer's to clear.

Only one stand-in can hold the ports. If a run produces nothing, look for a
stand-in left over from the run before.

## A real take

Needs a wearer: someone has to put the headset on. Ask for one take and say
exactly what to do in it. What has worked:

1. Headset on, start the app. Answer the spatial data prompt if it appears.
2. Start the phone app with `-takeLog YES` (below).
3. Hold the phone still with its screen towards the headset until both say
   paired. About 5 s.
4. Film for a minute or two. Move a hand and the head quickly at some point.
5. For a measurement of the alignment: at the end, somewhere else in the
   room, turn the screen back to the headset for a few seconds.

To check the alignment, the re-scan should be well away from the pairing
spot and the phone turned: say the distance plainly (for example, "across
the room, by the door").

Before the take: clear the headset's old take logs (`a shell rm -rf
/sdcard/Android/data/dev.onlooker.testapp/files/onlooker`), so the take's
is the only one. The wearer unplugs the headset to wear it; it must be
plugged in again before its log can be fetched.

Then fetch both take logs and the recording, as below, and look at the
recording: fast movement (does content lag the camera image?), the last
position (is content still on its spots?).

### The take logs

Both apps write a take log, one JSON line for each thing that happened:
the headset to `/sdcard/Android/data/<package>/files/onlooker/`, the phone
to its Documents/Logs, one file each time the app starts. The phone writes
one only when started with `-takeLog YES`:

```sh
xcrun devicectl device process launch --terminate-existing \
    --device <phone identifier> -- dev.onlooker.app -takeLog YES
```

Launch options can be combined (`-takeLog YES -standInKey YES`). The headset's
lines are in the format the core's replay reads, so a take also replays
through the aligner. After a take, fetch the logs and the video:

```sh
adb -s <headset serial> pull /sdcard/Android/data/dev.onlooker.testapp/files/onlooker <out>/
xcrun devicectl device copy from --device <phone identifier> \
    --domain-type appDataContainer --domain-identifier dev.onlooker.app \
    --source Documents --destination <out>/phone
core/build/onlooker_replay <out>/onlooker/take-<...>.jsonl
```

What the lines say:

| Log | Line | Fields |
|---|---|---|
| Headset | `frame` | `ht` when its drawing ended (headset clock); `pt` the moment it carries and `key` the key image it was drawn for (phone clock); `from` the time of the phone pose it was drawn from; `dt` the moment in the headset's clock; `off` the clock offset; `lh`, `rh` the hands, in the core's axes; `lt`, `rt` the two times the headset states for each hand (asked for, seen) |
| Phone | `picture` | `pt` when it was shown; `for` the moment it carries; `image` the time of the camera image under it; `from` its pose's time; `turn` how far the phone turned between the two, in degrees, and `turned` whether the picture was moved for it; `waited` how long it waited for its camera image |
| Phone | `unmatched` | `for` the moment; `why` |
| Phone | `counts` | Every 5 s, what happened since `since`: camera `frames`, `keyFrames` (and `keyFramesBusy`, key frames not kept because the one before was still being scaled), `pictures` shown, `unmatched`, `breaks`. `processor` is the processor seconds the app used in that time, on all cores together (not the graphics chip, not the system's camera process). `thermal` is how hot the phone says it is (0 nominal, 1 fair, 2 serious, 3 critical) and `lowPower` whether Low Power Mode is on: the two known reasons for a phone to slow its camera |
| Phone | `sound` | The person's choice (`sources`: `both`, `headset` or `phone`) and whether the microphone is allowed, each time either changes |
| Phone | `microphone` | `on`: the microphone was asked to listen, or to stop |
| Phone | `microphoneFormat` | The first block after the microphone starts or changes: its `rate`, `channels`, the time of its `first` sample, how many `samples` it has, and `latency`, what the system says the microphone's input latency is, in seconds (not taken off the times). `first` against the `microphone` line before it is how long the microphone took to start |
| Phone | `record` | `soundRate` and `soundChannels`: the file's sound format (0: no source's was known when the recording began); `sources`, the choice; `microphone`, whether it was listening |
| Phone | `recordEnd` | `soundSamples` written for each channel, at `soundRate` (short of the file's by up to half a second: written before the file closes); `soundDropped`, packets not written. For the headset's sound, in its own samples: `soundBreaks`, with the silence put in (`soundSilence`) and the samples left out (`soundSkipped`); `soundLate`, samples that came after their stretch was written. The same for the microphone: `microphoneBreaks`, `microphoneSilence`, `microphoneSkipped`, `microphoneLate` |
| Phone | `link` | `sound` packets read; `soundDropped` of them not taken in time; `reopened`, listening sockets that died and were made again (iOS takes them from an app that was in the background); `lost`, the headset gone quiet; `sessions`, headset sessions seen; `pairingWorld`, the world the headset says its alignment was made in (`pw`; `none`: it has no alignment), and `drawing`, whether it says its app is drawing (`dr`: `yes`, `no`, or `unknown` when it has not said); `unopened`, datagrams that did not open (no key); `oldVersion`, datagrams from an app of an older protocol version; `videoRefused`, video connections from an address that said no good hello |
| Phone | `depth` | Once a second, when the camera was asked for people or depth: the person mask's size (`maskWidth`, `maskHeight`), the share of it that is a person (`personShare`), the phone's estimate of the people's distance in metres (`personDepth`, median); the scene depth's size, its value at the middle (`sceneCentre`), the shares the sensor is sure and half sure of (`sceneSure`, `sceneHalfSure`), and the sensor's distance where the mask says person (`sceneAtPeople`). -1 where there is none |
| Phone | `tracking` | Each change in what ARKit says of its tracking and its map, as `state`: `limited.relocalizing, map extending` and the like |
| Phone | `screen` | The stage, at each change (`shows`): `code`, `findingRoom`, `headsetAway`, `notLinedUp`, `connecting` or `receiving` (PROTOCOL.md, "What the phone shows"). The core works it out from the facts in the lines below; nothing else decides what the screen shows |
| Phone | `restoring` | At the start: ARKit was started from the kept map, of `bytes` |
| Phone | `keptMapUnusable` | At the start: the kept map could not be read, so a new world is made |
| Phone | `restored` | ARKit says it tracks normally again: the search for the room is over |
| Phone | `lookingAgain` | ARKit lost its place and looks for it in the same map (back from the background, mostly): finding the room again |
| Phone | `keptMapDropped` | The person tapped "Pair again" while the phone was finding the room |
| Phone | `world` | A new world was made, with its `id`: tracking started afresh, the record of the pairing dropped. The line before says why: `keptMapUnusable`, `keptMapDropped`, or `hello` with `reset`. With none of them, the camera was away with no headset lined up, so there was no place to find |
| Phone | `oldHeadset` | At each change (`calling`): a headset of an older protocol version started calling, or has gone quiet. The screen says the headset needs an update while it calls |
| Phone | `paired` | A headset's ping said its alignment is for this `world`: the pairing is on record from here, and the map is kept |
| Phone | `bye` | The headset said it is closing; `forget`: it dropped its pairing, and so does the phone |
| Phone | `returned` | The app is in front again after the background; the link is told to make its sockets again |

The headset's system log is no record of a take: other services fill its
buffer within minutes.

A desk run against the stand-in: a headset that has just woken may not
start the app (no process, the shell takes over after some 15 s). Wake it,
wait a few seconds, then start the app; check `pidof` before relying on it.

Batch the questions. Each take costs the wearer a few minutes; a run on the desk
costs nothing.

## Captures

Logs, stills and videos from takes are not committed: the logs carry
network addresses, and the pictures show a person and their room. Keep them
outside the repository or in `build/`, which git ignores. The three
recordings in `core/tests/data/` are the exception, kept for the tests; the
phone's address in them is replaced with `192.0.2.1`.
