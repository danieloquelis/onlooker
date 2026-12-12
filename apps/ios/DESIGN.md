# iPhone app: screens and look

**Decided, 2026-12-11:** the look and the screens below, from the third round
of mockups (v3). Rounds 1 and 2 are kept beside it on the canvas only as
history: v1 had the right idea but every icon in its own colours; v2 was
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
3. **Pair.** The QR code, "Look at this code with the headset", and a status
   line until the headset answers. The same screen is used to pair again.

**Camera refused:** what it means and a button to iOS Settings.

The camera, which is home from then on:

- **Top:** the headset pill (green dot when connected; tap to pair again) and
  the link's frame rate and delay.
- **Bottom bar:** PHOTO / VIDEO, the last photo or video (opens the library),
  the shutter (white ring; white disc for a photo, red for a video), settings.
- **Recording:** the time in a red tag at the top. In the bar, where the modes
  were: "Saving layers · 0 dropped". The shutter becomes a red square.
- **The phone lost its place:** a sheet over the camera. Pair again, or keep
  filming.
- **Library:** photos and videos, All / Photos / Videos. Items saved with
  their layers are marked.
- **Settings:** the headset (paired when, pair again); record video, or video
  and layers; quality; AirPlay or HDMI; what was allowed; "Data collected:
  None".

Pairing again is reached three ways: the headset pill, the warning sheet, and
Settings.

## Open

- **Photos** were added in the mockups. PLAN.md's step 5 plans video only. A
  photo is one composited frame; whether it is in the first release is not
  decided.
- The dropped count could show only when it is above zero.
