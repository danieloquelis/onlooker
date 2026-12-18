# apps/android

The Onlooker Android app. Kotlin and Compose. So far it has one screen: the
pairing code over the camera's image, with the phone's side of the link
listening and the tracker sending a pose for each camera frame. It does
nothing yet with the pictures a headset sends back. Beside it are the video
decoder in Kotlin, the link check and the ARCore experiment below.

## Layout

```
settings.gradle.kts, build.gradle.kts   the Gradle project
gradle/libs.versions.toml               the versions of the plugins and libraries
app/
  build.gradle.kts                      the app: SDK levels, the NDK, the core's CMake build
  src/main/cpp/                         the core built from source, and its JNI wrapper
  src/main/kotlin/dev/onlooker/app/
    core/OnlookerCore.kt                the core's version, and the JNI functions
    core/PhoneLink.kt                   the phone's side of the link
    core/VideoDecoder.kt                the decoder and its frames
    MainActivity.kt                     the one screen: the pairing code
    pairing/                            the code, the key, the phone's address, the phone models, the poses
    tracking/                           the tracker (ARCore) and the phone's clock
    picture/                            the headset's pictures: decoding them, and putting them over the camera's images
    check/                              the link check
    experiment/                         the ARCore experiment
```

## Building

Needs JDK 17 and an Android SDK with platform 36, build tools 36.0.0,
CMake 3.22.1 and NDK r27c (27.2.12479018). Unity 6000.x with Android build
support ships all of them.

`local.properties` (not committed) says where the SDK is:

```
sdk.dir=<the Android SDK>
```

```sh
cd apps/android
./gradlew assembleDebug        # app/build/outputs/apk/debug/app-debug.apk
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n dev.onlooker.app/.MainActivity
```

On Windows the NDK must be at a path without spaces: CMake calls `clang++`
by its short name there, and the link then leaves out the C++ library. A
long path to the repository breaks the native build too; give it a short
folder in `local.properties`:

```
onlooker.cxxDir=<a short folder>
```

## The pairing screen

`MainActivity` shows the pairing code (docs/PROTOCOL.md, "The pairing QR")
upright at the centre of the display, and listens on the protocol's ports
while it is in front.

- The text is the core's (`onlooker_pair_url_format`): the phone's IPv4
  address on its Wi-Fi network, the control port, a key and the size. The
  code is drawn again when the address changes. Off Wi-Fi there is no code.
- The key is 16 letters and digits from the system's random source. A new
  one is made each time the screen comes to the front. It is not kept.
- The code is 50 mm wide. The pixels for that come from the display's
  width in millimetres, which the phone model's profile has. Each module's
  edges fall on whole pixels.
- The grid of modules comes from ZXing's encoder, error correction level M.
- `pairing/PhoneProfile.kt` has, for each phone model, the display's width
  and where the back lens is from the centre of the display: the lever the
  headset needs. Both are measured by hand. A model that is not listed
  shows no code and answers no headset, and the screen says so. The Galaxy
  S24 is the one model listed.

A debug build writes the code's text and where the code was drawn to the
log under `OnlookerPair`. The text has the key in it.

### What it found on a Galaxy S24

| What | Measured | Mark | |
|---|---|---|---|
| The code's centre against the display's | half a pixel off, of 1080 by 2340 | within 1 pixel | pass |
| A code drawn from the pixels per inch Android reports (415.636), by ruler | 49.1 mm, both ways | 50 mm within 0.5 | fail |
| The code drawn from the profile, by ruler | 50 mm, both ways | 50 mm within 0.5 | pass |
| A stand-in headset given the code's address and key, 4 s | 20 pings, 20 pongs | every ping answered | pass |
| The same with another key | 20 pings, no pong | none answered | pass |

So the code is drawn from the profile: the display is 64.8 mm across, and
the code 833 pixels. The S24's lever, from a ruler on its back and the
maker's body size, is [44.4, -23.5, 7.6] mm.

Not checked: the lever against a headset's readings, and a headset reading
the code.

## The tracker

`tracking/TrackerView` runs ARCore with the camera that gives the most
frames a second, waits for each camera frame, draws its image behind the
pairing screen and hands on its pose. `pairing/PairingSession` sends each
pose to the headset (docs/PROTOCOL.md, `pose`).

- ARCore's camera pose is the wire's as it is: its axes are the sensor
  image's right and up, the lens looks along -z, and its world is
  right-handed with y up.
- The lens's numbers (`intr`) are ARCore's for the camera image it draws.
  They go out in `info` with the first camera frame.
- A frame's time is ARCore's, which counts from the phone's start, put on
  the phone's clock. `tracking/PhoneClock` sets that clock from the date
  once, when the app starts.
- Every frame is a key frame while the camera gives 30 a second.
- The epoch goes up when the step between two tracking frames differs from
  the step before by more than 2 cm, and when the map is made anew.
- A headset that has just read the code says hello with `reset`. The
  tracker then starts again with a clean map, as a new ARCore session, and
  the phone's world gets a new id.

A debug build writes a line a second to the log under `OnlookerPair`: the
frames, how many tracked, the epoch, the lens, and how far up in the
tracker's pose is from up by the phone's gravity sensor.

### What it found on a Galaxy S24

The phone lying still, the stand-in headset run on the phone itself with
the code's address and key, 15 to 20 s a run.

| What | Measured | Mark | |
|---|---|---|---|
| Poses the stand-in headset got a second, once tracking | 30.0 in 12 seconds of 17, 29.0 to 31.0 in the rest | 29 | pass |
| Key poses | every pose | every pose at 30 a second | pass |
| Up by the pose against up by the gravity sensor | 0.63 to 0.65 degrees | 2 degrees | pass |
| The lens the stand-in headset was told | 1278.5, 1273.0, 944.3, 557.1 of 1920 by 1080 | | |
| The lever it was told | [44, -24, 8] mm | the profile's | pass |
| The epoch over a new pairing, two runs | up by one each | up by one | pass |
| Frames not tracking after a clean map | 26 to 31, about a second | | |

Not checked: the phone moving, a headset reading the code, and the lens's
numbers against anything but ARCore's word.

## The picture

`picture/PictureFeed` decodes the headset's video on a thread of its own.
`picture/Compositor` puts each picture over the camera's image, on the
tracker's drawing thread (docs/DESIGN.md, "How one frame travels"):

- The camera's image of each key frame is kept, scaled to the picture's
  width: the last 12, each with its time and the camera's rotation.
- A picture goes over the image taken nearest its moment, within half the
  time between two key images. One whose image has not come yet waits, four
  at most. When several can be drawn in one camera frame, the newest is.
- The picture is moved by the turn between the pose it was drawn from and
  its key image (`onlooker_picture_correction`). A turn under 0.005 degrees
  is left alone.
- `colour + camera * (1 - alpha)` in linear light, in one shader.
- The result is drawn to the screen while pictures come; after half a
  second without one the plain camera is shown.

The code is in front until the headset's pings say it has an alignment made
in the tracker's map. "Pair again" shows the code again; it goes when the
headset's count of locks has gone up (PROTOCOL.md, `ping`).

Not built: recording, photos, sound, people in front of content, depth.

### What it found on a Galaxy S24

With `onlooker_fake_headset` on the phone itself, given the key the code
shows, for 30 seconds of `core/tests/data/headset-stream.olv`. The phone
stood propped up, its camera seeing the room.

| What | Found | Mark |
|---|---|---|
| The code goes when the stand-in says it is locked | yes | yes |
| Pictures drawn, of those decoded | 834 of 843 | 95% |
| Pictures drawn a second | 30 | 30 |
| Pictures with no camera image to go over | 0 | 0 after the first second |
| The camera texture's top left is the image's top left | yes | yes |
| The recording's orange block, where the picture puts it on the screen | 88 to 90% of that area orange in 4 screenshots of 6, 8% in 2; none one block lower | there |
| From a picture's moment to the frame it is drawn in | 48 to 64 ms; 343 ms at the start | |

The 9 pictures not drawn came in the first second, several at once, and
gave way to a newer one. The block is in the recording for part of its 3
seconds only.

Not checked with the stand-in: the turn being undone the right way (the
phone stood still).

### With a Quest 3

Two pairings in one run of the package's test app, the phone propped up
for each pairing and then carried about.

| What | First pairing | Second pairing |
|---|---|---|
| The lock | 7.8 s after the scan, 8 readings, fit 1.5 mm | 6 readings, fit 1.2 mm |
| The code seen again, from where the alignment puts it | 2.1 mm | 1.2 mm |
| Pictures drawn, of those decoded | 6301 of 6621, 30 a second | 3015 of 3223, 30 a second |
| From a picture's moment to the frame it is drawn in (median) | 50 ms | 42 ms |
| Pictures the headset sent that were lost or left out | 0 | 0 |
| The content | in the picture, "a bit off" from where the headset shows it, by eye | not said |
| The tracker's first one-frame step after the lock | 89 s | 55 s |
| One-frame steps of 4 mm or more after the lock | 43 in 428 s | 17 in 111 s |
| Of them over 20 mm, which raise the epoch | 9, the largest 350 mm | 2 |
| Where they left the phone's world, added up | 46 mm off after 120 s, 400 mm after 225 s | 62 mm off after 110 s |

ARCore corrects its map in steps that take one frame: the pose moves 4 to
24 mm, now and then far more, between two frames with steps of 1 to 3 mm
on both sides. After each the headset's alignment is off by that much.

`pairing/PairingSession` adds these steps up as arrows from the moment the
code goes away. The app tells the person filming to pair again when the sum
passes 20 mm, or at once after a single step over 20 mm, which also raises
the epoch (PROTOCOL.md, `pose`). Run over the poses of these two pairings,
the rule tells 94 s and 56 s after the lock, at 25 and 24 mm; the single
steps alone would tell at 108 s and 56 s. Not seen on the phone itself.

Not known: whether the content was off before the first step, and whether
the tracker steps less once it has seen the area.

## With a Quest 3

One run of nearly four minutes with the package's test app, the phone
propped up for the pairing and then carried about, up to 1.25 m from where
it was paired.

| What | Found |
|---|---|
| The lock | 7.8 s after the scan, from 8 readings, fit 1.5 mm; the code seen again 2.1 mm from where the alignment puts it |
| Pictures the headset sent | 6608, none lost or left out |
| Pictures drawn | 6301 of 6621 decoded, 30 a second |
| From a picture's moment to the frame it is drawn in | 50 ms (median) |
| The content | in the picture, "a bit off" from where the headset shows it, by eye |
| Jumps of the tracker after the lock | 6: four of 21 to 23 mm, one of 41 mm, one of 350 mm, each within one frame |

After a jump the headset's alignment no longer fits, by as much as the
jump. The app then tells the person filming to pair again. Whether the
content was off before the first jump, 116 s in, is not known.

## With a Quest 3

The headset runs the Unity package's test app (docs/DEVELOPING.md, "The
Unity package and its test app"), built here with Unity 6000.2.12f1 on
Horizon OS v210. The mark: the headset says the pairing is locked within
10 s of the phone being held still.

Four runs. The fourth locked.

| What | In the hand, 0.35 to 0.5 m | Propped up, 0.64 m | Propped up, 0.5 m |
|---|---|---|---|
| The headset read the code and reached the phone | yes | yes | yes |
| Poses the headset got | 30 a second | 30 a second | 30 a second |
| Readings | 21 | 36 | 105 |
| Readings with a measured width, 50.3 to 50.8 mm | 19 | 4 | 62 |
| Readings with a width of exactly 100 mm, twice as far away | 2 | 28 | 37 |
| Readings with a width of exactly 50 mm, 0.49 m from the code | 0 | 3 | 6 |
| How far the code leans, by the headset and by the phone's own pose | within 1.4 degrees | within 1.1 degrees | not worked out |
| The epoch after the clean map | went up six times in 2 s, the phone moving at 0.35 m/s | went up once | went up once |
| First lock | none | none | 7.8 s after the scan, 4.5 s after the phone tracked again (mark: 10 s) |

The third run is left out: the phone was on another network and the headset
never reached it.

In the fourth run the headset paired five times, each time the code stayed
in view.

| Locks | Heading from | Fit | The code seen again |
|---|---|---|---|
| 3 | the code's rotation, -92.29 to -92.38 degrees | 0.4 to 1.0 mm | 0.2 to 1.1 mm from where the alignment puts it |
| 2 | positions, 91.75 and -64.34 degrees | 184 and 187 mm | 82 to 84 mm off |

The two poor locks each had a reading of exactly 50 mm among their six.
Such a reading passes the width limit but lies 0.49 m from the code. The
phone stood still, so the core took the fit after 1.5 s although its doubt
was 21 degrees.

What kept the first two runs from locking:

- In the hand, the first four good readings came in the second the tracker
  takes to start again with a clean map, so no pose matched them. After
  that the phone and the head were moving.
- At 0.64 m most readings had a width of exactly 100 mm. The core drops
  those.

Not checked: the lever and the heading against anything but the headset's
own readings, the phone moving after a lock, and the phone's own log in any
of these runs.

## The link check

`check/LinkCheckActivity` is the phone's side of the link with no camera and
no tracking. It listens with the stand-ins' key, sends a made-up pose 30
times a second, and takes the video a stand-in headset sends: each packet
goes to the decoder, and each decoded frame is drawn, its colour half over a
chequered ground through its alpha half. Once a second it writes its counts
to the log under `OnlookerLinkCheck` and on the screen.

The stand-in headset is the core's `onlooker_fake_headset`, built for
Android with the core's tests (docs/DEVELOPING.md, "Core") and run on the
phone itself from the shell, so it needs no headset and no network:

```sh
adb shell am start -n dev.onlooker.app/.check.LinkCheckActivity
adb shell "cd /data/local/tmp/onlooker && ./onlooker_fake_headset 127.0.0.1 data/headset-stream.olv --seconds 30"
adb logcat -d -s OnlookerLinkCheck
```

The phone must be unlocked: the screen starts the link when it is in front.

Pass marks:

- every frame the stand-in headset writes is received, none left out;
- every frame received decodes: none failed, one decoder session;
- of the frames decoded, 99 in 100 reach the screen.

### What it found on a Galaxy S24

Android 17, 30 seconds of `core/tests/data/headset-stream.olv`, the
stand-in headset on the phone itself.

| What | Measured | Mark | |
|---|---|---|---|
| Frames the stand-in headset wrote, and frames received | 899 and 899, none left out | all | pass |
| Frames decoded | 899, none failed, one session | all | pass |
| Frames that reached the screen | 898 of 899 | 99 in 100 | pass |
| Pictures a second | 30 | | |
| Poses the stand-in headset got | 30.0 a second | | |
| Decoding one frame, median over a second | 8 to 21 ms | | |
| Copying a decoded frame for drawing | 0.6 to 1.5 ms | | |

The picture on the screen is the recording's: an orange cube with white
edges, the chequered ground showing wherever the frame is see-through.

Not covered: a real headset, the network between two devices, the camera
and the tracker. The poses, the lens and the lever are made up.

## The ARCore experiment

How well ARCore tracks, how exactly the camera stamps its frames, and what
depth it gives (docs/ROADMAP.md, "Next"), in numbers against pass marks
written beforehand (`experiment/Marks.kt`). It shows the camera with the
figures over it, and logs one JSON line for each thing to logcat (tag
`OnlookerExperiment`) and to a file.

```sh
adb shell am start -S -n dev.onlooker.app/.experiment.ArCoreExperimentActivity
adb logcat -s OnlookerExperiment
adb pull /sdcard/Android/data/dev.onlooker.app/files/experiment <out>/
```

Start options, as on the headset: `--es fps 30`, `--es depth off`,
`--es update latest`, `--es gyro off`.

A stretch counts as standing still while the gyroscope says the phone does
not turn, and is judged from 10 s on. To measure:

1. Move the phone about until the screen says `tracking: TRACKING`.
2. Stand it against something fixed, looking into the room. Leave it a
   minute or more.
3. Carry it around and put it back in the same place. Leave it 30 s.

The lines: `start` and `camera` (what the phone offers and what was
chosen), `lens`, `counts` every 5 s (the frames' rhythm, how old a frame
is when it reaches the app, the depth), `tracking` at each change, `jump`
for a step over 20 mm between two frames, `still` for each stretch of
standing still, `return` for how far a stretch is from the one before.

The app asks for `HIGH_SAMPLING_RATE_SENSORS`: without it ARCore gets the
motion sensors 6 times a second on a Galaxy S24 and tracks one frame in
three.

### What it found on a Galaxy S24

Android 17, ARCore 1.58, indoors, one phone, three runs. Marks are in
`experiment/Marks.kt`.

| What | Measured | Mark | |
|---|---|---|---|
| Camera frames a second | 30, the only rate ARCore offers | 29 | pass |
| Steps within 1 ms of the middle step (33.33 ms) | all | 9 in 10 | pass |
| A frame's age when it reaches the app, depth off, 95 in 100 | 68 ms | 100 ms | pass |
| The same, depth on | 139 ms | 100 ms | fail |
| Standing still, settled, 183 s: farthest from its mean place | 3.1 mm | 5 mm | pass |
| The same: farthest turn from where it began | 0.04 degrees | 0.2 degrees | pass |
| The same: turn from one frame to the next, 95 in 100 | 0.0047 degrees | 0.005 degrees | pass |
| Standing still, just set down: biggest step between two frames | 22 mm, 107 mm | 20 mm | fail |
| Put back where it stood | 18 mm | 30 mm | pass |
| Depth images a second | 30 | 10 | pass |
| Share of the depth image with a distance | all | 0.8 | pass |
| Depth at the picture's centre, a black seat 1.60 m away by tape | 1.26 to 1.31 m | within 10 cm | fail |

- The frames' times are on the clock since boot
  (`SENSOR_INFO_TIMESTAMP_SOURCE` realtime). ARCore's time for a frame is
  17 ms after the camera's own at a 20 ms exposure and 22 ms at 30 ms: the
  middle of the exposure, not its start.
- A phone that has just been set down creeps 5 to 10 mm in its first 20 to
  30 s. In two stretches of three ARCore then corrected its map in one
  step: 22 mm and 0.1 degrees, 107 mm and 2.6 degrees. After that it held.
- The turn of a phone put back was not measured.
- Depth is 160 by 90, worked out from the camera's images: the phone has
  no depth sensor. Standing still, ARCore is sure of 6 in 100 of its raw
  depth; after the phone has moved, of about 40. ARCore gives no mask of
  people.
