# apps/android

The Onlooker Android app. Kotlin and Compose. So far it is a shell: one
screen that loads the core through JNI and shows the core's version and the
protocol version it speaks, and the ARCore experiment below.

The core has no video decoder for Android yet (`core/src/video/no_decoder.cpp`).

## Layout

```
settings.gradle.kts, build.gradle.kts   the Gradle project
gradle/libs.versions.toml               the versions of the plugins and libraries
app/
  build.gradle.kts                      the app: SDK levels, the NDK, the core's CMake build
  src/main/cpp/                         the core built from source, and its JNI wrapper
  src/main/kotlin/dev/onlooker/app/
    core/OnlookerCore.kt                the core's C API in Kotlin
    MainActivity.kt                     the one screen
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
