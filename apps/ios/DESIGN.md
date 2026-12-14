# iPhone app: screens and look

**Decided, 2026-12-11:** the look and the screens below, from the third round
of mockups (v3). Rounds 1 and 2 were taken off the canvas on 2026-12-13:
v1 had the right idea but every icon in its own colours; v2 was
consistent but flat and grey.

The mockups are a design canvas on claude.ai (private to the owner). Its
sources, and the scripts that generate them, are in [`mockups/`](mockups/).
This page is what the app is built from; the canvas only shows it.

## Rules

- **A camera app first.** The camera picture fills the screen. Controls sit on
  one frosted bar at the bottom, as in the system Camera app. Nothing covers
  the picture that the person filming does not need while filming.
- **One icon.** Every icon is the same tile: a squircle (a superellipse,
  |x|^5 + |y|^5 = 1, the iOS icon curve) with a top highlight and a soft
  shadow, and a white line glyph on it. Glyphs are one family: 24-point grid,
  round ends. The tile's tone says what it is:
  - **Brand** (violet) for what a screen is about: the headset, camera and
    network permissions.
  - **Glass** (clear, frosted) for list rows and extras.
  - **Warn** (amber) for "the phone lost its place", only.
- **One brand colour**, violet `#8B7CFF`. Other colours are status only:
  green `#5BD69A` for connected and allowed, red `#FF453A` for recording,
  amber `#FFB340` for the tracking warning.
- **Glass** for everything that floats over the picture: frosted, with a thin
  light edge. Squircle corners on cards and buttons.
- **Type:** Outfit. 700 for titles, 600 for labels and buttons, 400 for body.
- **Buttons:** white for the one main action on a screen, glass for the rest.
- **Words:** plain. Say what happens, no slogans. No headset brand is named.

## Screens

First launch, once:

1. **Welcome.** "Film what the headset shows", one line on what it does,
   "Free · Open source · No account", Start.
2. **Permissions.** Camera (back camera only) and local network, each with why
   and an Allow button that brings up iOS's own prompt. Photos is asked for
   only when the first video is saved there. "Videos stay on your phone. No
   account. Nothing is uploaded." Continue is live once both are allowed.
   The microphone has a card too (2026-12-14), for voices and the room in
   the videos; Continue does not wait for it. A person who skipped it, or
   who had the app before it, is asked the first time the camera screen
   comes up with the phone's sound chosen.
3. **Pair.** The QR code, "Look at this code with the headset", and a status
   line until the headset answers. The same screen is used to pair again:
   the status line follows the headset ("Lining up · hold still", then
   "Lined up") and the code closes by itself. Done at the top is for a
   headset that does not say where its pairing stands. It
   lies over the live back camera, blurred: the camera is on while pairing
   (it keeps track of where the phone is), and the person sees that it is.
   If tracking has not been normal for 2 seconds, the status line says "The
   camera can't see enough" (covered, dark, or facing something blank).
   The library and settings stay in reach: the last item at bottom left and
   settings at bottom right, at their places on the camera bar, with the
   Wi-Fi hint between them where the shutter would be.

**Camera refused:** what it means and a button to iOS Settings.

The camera, which is home from then on:

- **Top:** the headset pill (green dot when connected; tap to pair again) and
  the link's frame rate and delay.
- **Bottom bar:** PHOTO / VIDEO, the last photo or video (opens the library),
  the shutter (white ring; white disc for a photo, red for a video), settings.
- **Recording:** the time in a red tag at the top. In the bar, where the modes
  were: "Recording", and "Recording · 3 dropped" only when pictures were
  dropped. The shutter becomes a red square.
- **The phone lost its place:** a banner under the top bar, with Pair again
  and a close button. Not a sheet: a sheet came up over the library during a
  real take and trapped the person (2026-12-13). Never shown over the code.
- **Library:** photos and videos, All / Photos / Videos. Each opens to share,
  save to Photos, or delete.
- **Settings:** the headset (its state, pair again); quality; sound
  ("Both", "Headset" or "Phone"; the user, 2026-12-14; docs/DESIGN.md,
  "Sound"); what was allowed; versions and licences. The mockups' "Data
  collected: None" block was taken out (the user, 2026-12-14): not needed.

Pairing again is reached three ways: the headset pill, the lost-place banner,
and Settings.

## Decided since the mockups

**2026-12-12**, by the user:

- **Photos are in the first release.** A photo is the next composited
  picture, saved as HEIF. PLAN.md's step 5 says so.
- The dropped count shows only when it is above zero.
- iOS 26 at least, with the system's own glass (Liquid Glass).
- The pairing screen shows the live camera behind the code, blurred less
  than the mockup (12 points and 30 % darker, against 26 points at half
  brightness), so the room stays recognisable. No line explaining the
  camera's light: the picture shows it.

**2026-12-13**, by the user: the pairing screen keeps the library and
settings in reach (they could not be reached from the code before), at the
same places as on the camera bar.

Left out of the first release, though the mockups show them: recording the
layers apart (video and layers), and output to AirPlay or HDMI. Both are in
"What comes after the first release" in [the design](../../docs/DESIGN.md).

## How it is built

**Built, 2026-12-12.** See [README.md](README.md) for the layout.

- **Two layers.** `OnlookerKit`, a Swift package, holds everything that is
  not a screen: the core's Swift wrapper (`OnlookerCore`), pairing, the
  camera, the picture, recording, the library and the live session. It
  builds and is tested on the Mac. The app holds the screens and the design
  system only.
- **Seams for testing.** The camera is a protocol (`CameraSource`): ARKit on
  the phone, a made-up camera in tests. The screen is a protocol
  (`PictureSink`). The camera screen talks to the session through a protocol
  (`CameraControlling`), so every screen has previews with stand-ins.
- **Threads.** Camera frames on ARKit's queue send poses and keep key images.
  The headset's video is decoded on a thread of its own, every packet, in
  order. Compositing, the screen, the recording and photos are on one picture
  queue, with at most 2 pictures waiting (more are skipped, never decoded
  out of order). The interface gets a status twice a second. The app is
  Swift 6 with strict concurrency.
- **One place for numbers.** The measured thresholds are in
  `OnlookerKit/Sources/OnlookerKit/Tuning.swift`, each with where it came
  from. Per-model figures are in `PhoneProfile.swift`. The look's colours,
  sizes and type are in `App/Sources/DesignSystem/Theme.swift`.
- **The glyphs** are generated from the mockups' own paths
  (`scripts/make_glyphs.py`), so the two cannot drift apart. The app icon is
  drawn by `scripts/make_app_icon.swift`.
- **Outfit** is bundled (SIL Open Font License, `App/Resources/Fonts/OFL.txt`)
  and scales with Dynamic Type.
- **Strings** are in a string catalog (`Localizable.xcstrings`), filled in by
  Xcode at build time. English only for now.
