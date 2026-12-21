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
  src/main/assets/                      the model that finds people (Google's selfie segmenter, Apache License 2.0)
  src/main/kotlin/dev/onlooker/app/
    core/OnlookerCore.kt                the core's version, and the JNI functions
    core/PhoneLink.kt                   the phone's side of the link
    core/VideoDecoder.kt                the decoder and its frames
    MainActivity.kt                     the screens, wired to the session
    session/                            one run of the app: what it keeps, its state for the screen, the take log
    pairing/                            the key, the phone's address, the phone models, the poses
    tracking/                           the tracker (ARCore), the phone's clock, the hold while it stands still
    picture/                            the headset's pictures: decoding them, and putting them over the camera's images;
                                        the people masks
    recording/                          the video file, and photos
    sound/                              the headset's sound and the microphone, placed and mixed for a file
    media/                              the photos and videos kept in the app
    ui/                                 the look (colours, typeface, glass, the tile) and each screen
  src/test/                             tests of the app's own rules, run on the computer
    check/                              the link check
    experiment/                         the ARCore experiment and the people-mask experiment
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

The pairing code (docs/PROTOCOL.md, "The pairing QR") is drawn upright at
the centre of the display, over the camera's image, dimmed.

- The text is the core's (`onlooker_pair_url_format`): the phone's IPv4
  address on its Wi-Fi network, the control port, a key and the size. The
  code is drawn again when the address changes. Off Wi-Fi there is no code.
- The key is 16 letters and digits from the system's random source. It is
  made once and kept while the app is installed ("Keeping a pairing").
- The code is 50 mm wide. The pixels for that come from the display's
  width in millimetres, which the phone model's profile has. Each module's
  edges fall on whole pixels.
- The grid of modules comes from ZXing's encoder, error correction level M.
- `pairing/PhoneProfile.kt` has, for each phone model, the display's width
  and where the back lens is from the centre of the display: the lever the
  headset needs. Both are measured by hand. A model that is not listed
  answers no headset, and the app says the phone isn't supported yet. The
  Galaxy S24 is the one model listed.
- The line under the code follows the headset (`ui/UiState.kt`,
  `PairingState.status`): "Looking for the headset", "Headset found · hold
  still", "Lining up · hold still" while the headset's pings say so, and
  "Lined up". "The camera can't see enough" shows when the tracker has not
  tracked for 2 seconds without a break, and "Join a Wi-Fi network" off
  Wi-Fi.
- The code goes by itself: the first time when the headset's alignment is
  in the phone's world, and after "Pair again" when the headset's count of
  locks has gone up, one second after "Lined up" shows. Done closes it for
  a headset that does not count its locks.

A debug build writes the code's text to the log under `OnlookerPair`. The
text has the key in it.

## The screens

They follow the iPhone app's (apps/ios/DESIGN.md), with its words.

- **Welcome**, then **Permissions**: a card for the camera and one for the
  microphone, each saying what it is for. Continue waits for the camera
  only. Android asks nothing for the local network, and saving to the
  gallery needs no permission.
- **No camera access**, when the camera was refused: what to do, and a
  button to the app's page in the system's settings.
- **The camera**: the picture fills the screen. On top, the headset pill
  (green dot while pictures come, amber otherwise; a tap pairs again) and
  pictures a second with their delay. One banner at most: "Lost its
  place" when the tracker has corrected its map since the headset lined
  up, "Not lined up", or "Headset away" when no headset is heard, or it
  said goodbye, or it says it is not drawing. Which one comes from the
  core's rule (`onlooker_phone_stage_of`). At the bottom, PHOTO / VIDEO,
  the last item, the shutter and settings. While recording: the time, and
  "Recording · N dropped" when pictures were dropped.
- **Settings**: the headset's state and Pair again, quality, sound, what is
  allowed, and versions with the licences' names.
- **Library** and its viewer: "The library".

The look is in `ui/theme/`: one background and one brand colour, the
Outfit typeface (SIL Open Font License, `res/raw/outfit_ofl.txt`), the
tile icon, and glass. Glass here is a see-through fill with a light edge,
not a blur: Android does not blur a camera view behind a panel.

## Keeping a pairing

- The key is kept in the app's private storage, so a headset that has it
  finds the phone again.
- The session (`session/LiveSession.kt`) lives as long as the app's
  process. When the app goes to the back it says `bye` (the headset shows
  the link lost at once and keeps its pairing), the tracker pauses, and the
  link keeps listening. When it comes back the sockets are made again and
  the tracker resumes in the same world, so no scan is needed. While the
  tracker finds its place again the screen shows a waiting mark and Pair
  again.
- The tracker's map is not kept between runs: ARCore has no way to save
  one on the phone. A new run of the app is a new world, and the headset
  must see the code once.
- A recording that is running when the app goes to the back is ended and
  kept.

### What it found on a Galaxy S24

With the stand-in headset on the phone itself, the phone propped.

| | Found |
|---|---|
| The app killed and started again, the stand-in still running with the old key | the stand-in is heard again, no new code read |
| The app at the back for 5 and for 20 seconds, then in front | `bye` sent; the same world on return; pictures again 1.4 s after |
| The tracker after the pause | tracks again in 0.5 s, in the same frame: the lens 20 mm from where it was |

The lens's place wandered by 15 to 40 mm in that run without any pause,
so 20 mm says the frame is the same one, not how exactly. Not checked:
a headset's own answer to `bye` and to the phone's return, a longer
time at the back, and the phone carried elsewhere meanwhile.

## Recording and photos

- The tracker's drawing thread hands each finished picture to
  `recording/PictureSinks`: the headset's picture over its camera image,
  or the camera image alone while no headset picture comes. One for each
  key image, so 30 a second.
- `TakeRecorder` draws it upright into a video encoder's surface, on the
  drawing thread, since the picture is a texture there. Everything after
  that is on the recorder's own thread: taking the encoder's output and
  writing the file. The video is HEVC, the size the first picture's.
- The file is a fragmented MP4 (Media3's `FragmentedMp4Muxer`), a
  fragment a second, so what was written plays even if the app is killed.
- A picture's time in the file is its camera image's time since the first
  picture's. A picture that is not later than the last one written, or
  that the encoder cannot take, is dropped and counted.
- Quality: High is 20 Mbit/s, the iPhone app's number. Standard is
  10 Mbit/s, chosen.
- A photo is the next finished picture, read back and written as a JPEG
  on a thread of its own. If none comes within a second there is no photo.
- The drawing thread's OpenGL configuration is one a video encoder's
  surface takes (`EGL_RECORDABLE_ANDROID`), and the recorder uses that
  same one. With another the context cannot draw into the encoder.

### What it found on a Galaxy S24

With the stand-in headset on the phone itself, sending its recording's
pictures and sound. Files were read with ffprobe and decoded whole with
ffmpeg.

| | Found | Mark | |
|---|---|---|---|
| Pictures in a 10 s recording | 301 in 10.2 s, none dropped | 95 in 100 of 30 a second | pass |
| The file | HEVC, 810 by 1440, decodes with no error | decodes | pass |
| Its sound, choice Both | AAC, 24000 Hz, 2 channels, 10.4 s, mean -25 dB | as long as the video within 0.5 s, not silent | pass |
| Sound placed | no breaks, no late samples; 46 ms of silence at the start | | |
| The app killed 6 s into a recording | the file plays: 5.1 s, 150 pictures, sound to 5.1 s | all but the last 2 s | pass |
| Choice Phone | the headset stops sending sound; the file's sound is the microphone's, 48000 Hz | | |
| A photo | a JPEG, 810 by 1440 | | |
| Library | lists the files, filters, shows one, copies it to the gallery, deletes after asking | | |

Not checked: a recording longer than 10 seconds, High quality, the
microphone's timing against the picture, the two sources heard together,
sharing to another app, and a recording across a headset's pause.

## Sound

- The phone tells the headset it takes sound (`snd` in `info`) when the
  choice is Both or Headset. The headset's packets are taken on the
  pictures' thread.
- The microphone (`sound/PhoneMicrophone.kt`) listens while the app is in
  front, the choice is Both or Phone, and it is allowed. Each block is
  stamped with the system's time for its first sample, on the phone's clock.
- A recording's sound (`sound/TakeSound.kt`) goes by the core: each source
  is placed by its timestamps (`onlooker_sound_track`), with silence for a
  hole, and the sources are added together (`onlooker_sound_mix`). Sound
  from up to a second before the first picture is kept. The file's rate
  and channels are the headset's if known when the recording starts, else
  the microphone's; a source at another rate is converted by straight
  lines between samples. The track is AAC.
- A change of the choice is for the headset and the microphone at once, and
  for a file from the next recording.

## The library

Photos and videos are files in the app's own `Media` folder, named
`Onlooker-<date>-<time>`; there is no database. The library lists them
newest first, all, photos or videos. The viewer shows one, and can share
it (the other app gets that one file to read), copy it to the gallery
(`Pictures/Onlooker` or `Movies/Onlooker`), or delete it after asking.

## The take log

Each run writes `take-<date>-<time>.jsonl` in the app's `Logs` folder
(`Android/data/dev.onlooker.app/files/Logs`), one JSON object a line with
`t` (the type) and `pt` (the phone's clock), as the headset's log has
them. Each line goes to the file at once.

| `t` | When | Fields |
|---|---|---|
| `start` | the run begins | `core`, `model`, `profile` |
| `world` | a new tracking map | `id` |
| `tracking` | the tracker starts or stops tracking | `state` |
| `hello`, `lost`, `bye`, `videoOpen`, `videoClose` | the link's events | `reset`, `forget` |
| `paired` | a headset has lined up with the phone's world | `world` |
| `screen` | what the phone shows changes | `shows` |
| `code` | the code comes or goes | `shown` |
| `pairAgain` | the person asks to pair again | |
| `link` | the link's state changes | the headset's pairing, locks, world and drawing, and the link's counts |
| `counts` | every 5 seconds | frames, tracking, key frames, poses sent, epoch, jumps, shift, pictures; whether the pose is held, how many holds have ended, and how far the tracker has wandered from the held pose, now and at most |
| `people` | every 5 seconds, while people are put in front of content | masks made and key images that got none, pictures composed with a mask and without, how often the headset said where the head is, and the last distance |
| `goodbye`, `returned` | the app goes to the back, comes to the front | |
| `sound`, `microphone`, `microphoneFormat` | the sound choice, the microphone on or off, its format | |
| `record`, `recordEnd` | a recording starts, ends | the file, the sound's format; dropped pictures and each source's breaks, silence, skipped and late samples |
| `photo` | a photo was taken | `file` |

There is no line for each picture.

## Tests

`./gradlew :app:testDebugUnitTest` runs the tests of the app's own rules
on the computer, without a phone: the tracker's jumps and summed
corrections, the camera hint, closing the code after pairing again, the
top bar's numbers, the take log's lines, the pairing screen's status
line, the sound held before a recording and the rate conversion, the
start option for people in front of content and the head's distance from
a wearer packet. What
needs the camera, the encoder, the screen or the core is checked on a
phone.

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

### Standing still

On a tripod, with a person moving in the picture, ARCore's place for the
phone wanders by tens of centimetres while the phone does not move. The
headset draws from that place, so the content drifts.

The gyroscope knows better. `tracking/StillHold` has two parts:

- `StillRule` says whether the phone stands. It takes the gyroscope's
  readings a second at a time. The phone has moved once the
  root-mean-square turn rate was over 0.012 rad/s in each of the last
  3 seconds, and stands once it was under it in each of them. In between
  it is what it was. Footsteps shake a tripod for a second or two; a hand
  is never quiet for three.
- `StillHold` gives every frame the pose the phone had when it came to
  rest, for as long as it stands. When the phone moves, the tracker's
  poses are used again, carried by the rigid step that puts the tracker's
  pose from 3 seconds before onto the held one. What the tracker drifted
  by while the phone stood is taken out.

The step at the end of a hold is the phone's own, so it raises no epoch.
A phone carried in a hand is never held. A phone picked up from a tripod
shows the held pose for the 3 seconds the rule needs, then the true one.

`--es hold off` at the start leaves the tracker's poses as they are, to
compare:

```sh
adb shell am start -S -n dev.onlooker.app/.MainActivity --es hold off
```

#### What it found on a Galaxy S24

Two runs of the ARCore experiment, which logs the gyroscope beside
ARCore's place once a second (`motion`). The rule's two figures come from
the first run; the marks for the second were written before it
(`experiment/Marks.kt`). Same room, tripod and phone in both.

| What | Measured | Mark | |
|---|---|---|---|
| On the tripod, a person walking and reaching in view, 86 s: seconds the rule says moved | 0 | 0 | pass |
| In a hand, held still and then moved slowly, 42 s: seconds the rule says still | 0 | 0 | pass |
| The hand's lowest reading over 3 seconds against the tripod's highest | 2.9 times (0.0176 against 0.0061 rad/s) | 2 times | pass |
| From picking the phone up to the rule saying moved | 2 s | | |
| Slid by hand on a table | seen as moved, 2 s after it began | | |
| ARCore's place on the tripod, from where it began | up to 44 cm in the first run, 86 cm in the second | | |
| ARCore's jumps on the tripod, second run | 8: seven of 20 to 36 mm, one of 239 mm | | |

- One second alone does not part the two: a footstep took the tripod to
  0.042 rad/s for a second, over a steady hand's 0.018.
- The turn the gyroscope adds up to in a second does not part them
  either: its own offset, about 0.08 degrees a second, is as much as a
  steady hand's.

Not checked: the hold itself in a take with a headset, a phone moved
without turning (on a slider), another phone's gyroscope, another floor.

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

Not built: recording, photos, sound, depth. People in front of content is
a trial, below.

## People in front of content

A trial, off unless the app is started so. The phone has no depth sensor,
so it cannot tell how far a real thing is, as the iPhone does (PROTOCOL.md,
"Distances"). It can find people in its image, and the headset knows where
its wearer is. Together:

- `picture/PersonSegmenter` finds the people in a camera image: MediaPipe's
  image segmenter with Google's selfie model, on the graphics chip. The
  image goes in upright at half size, 240 by 320.
- `picture/PeopleMask` makes the mask of each key image on a thread of its
  own. A key image that comes while the one before is being worked on gets
  none; a picture for such an image takes the mask of the key image next to
  it.
- The phone asks the headset for the content's distances and for where its
  wearer is (`dep` and `wr` in `info`).
- `Compositor` shows the camera in place of the content wherever the mask
  says person and the content there is farther than the person, by the
  core's rule and its numbers (`onlooker_depth_rule_get`): nearer by more
  than the margin, over the ramp. Content with no distance stays in front.
- The person's distance is the wearer's head's, along the way the lens
  looks, which the headset sends with each picture (PROTOCOL.md, "The
  wearer's place"). Everyone the phone sees is taken to stand there, as a
  flat sheet.

```sh
adb shell am start -S -n dev.onlooker.app/.MainActivity --es people head
adb shell am start -S -n dev.onlooker.app/.MainActivity --es people 1.5
```

`head` uses the headset's distance and leaves a picture alone that came
without one. A number of metres is used for such pictures instead: for a
take with a headset app that does not send the head's place. Opened from
the launcher, the app does none of this. The take log's `people` line says
what happened.

What it does not do:

- A hand held out towards the phone is taken to be as far as the head, so
  it goes behind content that is between the two.
- Another person in the picture is taken to be as far as the wearer.
- Content that is see-through has no distance in the frame, and stays in
  front of everyone.

### What it found on a Galaxy S24

With a Quest 3, the plain test app, one room, one wearer.

| What | Measured | Mark | |
|---|---|---|---|
| Masks a second, in the app, pictures coming | 30 | | |
| Key images that got no mask | 2 in 100 | | |
| Head's distance along the floor, wearer on tape marks at 1.0, 1.5, 2.0 m | 1.00, 1.54 to 1.55, 1.98 to 2.06 m | within 10 cm | pass |
| Cubes 1.19 and 1.29 m from the lens, wearer at 1.0 m: wearer in front | 6 stills of 6 | 9 in 10 | pass |
| The same cubes, wearer at 2.0 m: cubes in front | 7 stills of 7 | 9 in 10 | pass |
| Standing still: the cube changes sides | never, at one still a second | never | pass |

- The marks for the last four rows were set before the take. The first two
  rows are counts from the take log, with no mark.
- The head's distance was read from the two devices' logs and the test
  app's content log, not from the picture.
- With the phone tilted 4.8 degrees down and the head 0.8 m above the
  lens, the distance along the lens's look is 7 cm less than along the
  floor. The phone uses the first, as the content's distances are measured.
- The mask's edge trails a fast arm, and is ragged or missing when the
  person is nearer than about half a metre or half out of the picture.
- A cube level with the wearer was not tried, nor a hand held out, nor two
  people.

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
standing still, `return` for how far a stretch is from the one before,
`motion` every second (the gyroscope's highest and root-mean-square turn
rate, the turn it adds up to, how much the accelerometer wavered, and
ARCore's place).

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

## The people-mask experiment

Can the phone find the person in its own camera image fast enough and well
enough to put them in front of the headset's content? In numbers against
pass marks written beforehand (`experiment/MaskMarks.kt`). ARCore's camera
as the app sets it up; each camera image goes to the model
(`picture/PersonSegmenter`) when the one before is done. The screen shows
the camera with the mask over it and the figures, and a still of the screen
is saved every three seconds beside the log: by turns the person tinted,
and everything but the person covered.

```sh
adb shell am start -S -n dev.onlooker.app/.experiment.MaskExperimentActivity
adb logcat -s OnlookerExperiment
adb pull /sdcard/Android/data/dev.onlooker.app/files/experiment <out>/
```

Start options: `--es delegate cpu` runs the model on the processor,
`--es stills off` saves none. The phone's screen must be on: the experiment
stops while it is off.

The lines: `start`, `masks` (how many masks the model gives, and their
size), and `counts` every 5 s: camera frames and masks a second, one mask's
time and its parts (the model's picture, the model, reading the mask out),
a mask's age when it is ready, and the phone's thermal state.

### What it found on a Galaxy S24

Android 17, indoors, one run of 166 s on the graphics chip with stills on,
a person moving in the picture. Each figure is the middle of the run's 33
`counts` lines; the marks are in `experiment/MaskMarks.kt`.

| What | Measured | Mark | |
|---|---|---|---|
| Camera frames a second | 30.0 | 29 | pass |
| Masks a second | 27.3 | 29 | fail |
| One mask, 95 in 100 under | 32 ms | 33 ms | pass |
| A mask's age when ready, 95 in 100 under | 100 ms | 100 ms | at the mark |
| Thermal state, the whole run | 0 | 1 at most | pass |

- A mask is 240 by 320. Making one is the model's picture (6 ms), the
  model (18 ms) and reading the mask out (2 ms).
- The thread that makes the masks has the display's priority. At the
  default, Android moves it to the slow cores after a few seconds and the
  masks come about half as fast.
- What spoils a mask, in the stills: a fast arm or leg (the mask is of an
  older image than the one it is drawn over here), and a person nearer than
  about half a metre. The whole-body mark was not counted still by still.
- The processor in place of the graphics chip was not measured in a run
  that was kept.
- In the app, with a headset's pictures coming, the masks came at 30 a
  second ("People in front of content").
