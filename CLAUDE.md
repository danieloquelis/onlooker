# Onlooker

A phone films someone wearing an XR headset, and the video shows the headset's
digital content in the shot, from the phone's point of view, live. Open source
(MIT). First target: Meta Quest 3 with Unity, filmed by an iPhone 15 Pro.

**State, 2026-12-13:** the five spikes are done and the gate is passed. The
product is being built. Step 1 of the first release is done: `core/` has the
portable part (clock, pose history, alignment, control messages, video
packets) behind its C API, tested on the Mac. Step 2 (video) is done: the
VideoToolbox decoder passes its check on the Mac, and the AMediaCodec encoder
passes its check on the Quest 3. Step 3 (the link, and stand-ins in C++)
is built and run on the Mac and against the spike 5 apps on both devices:
every mark met except the headset app's frame rate (about 25 a second
against a stand-in, as in spike 5; DESIGN.md, "Link"). Step 4 (the Unity
package) passes its check: added to an app with no scene changes, it starts
by itself, pairs with the spike 5 phone app by the QR code and sends the
picture (one take, 2026-12-08), and its bench is no worse than spike 5's
(2026-12-12; DESIGN.md, "The extra view"). Its unknowns are measured
(2026-12-12): a URP app with HDR, post-processing and a renderer feature
gives a correct picture, passthrough holes work, 90 Hz holds; 120 Hz costs
about 4 late frames a second, from the readback, not yet fixed. Step 5 (the iPhone app) passes its check
(2026-12-13): it pairs with the Unity package's test app, shows 30 pictures
a second, records and takes photos; pairing again closes the code by itself
once the headset says it has locked, and a restarted phone app pairs again
from the code alone. Step 6 (one take together) is under way: the first
take (2026-12-13) passed the frame rate and pairing, failed on hands (drawn
about 51 ms after the camera image under them) and on skipped poses, and
did not reach 2 m for the re-scan. The fix is built: a picture carries the
moment it shows, the headset draws one for each of the phone's key images,
and the phone matches by that moment and undoes its own turn (DESIGN.md,
"How one frame travels"). Two takes with it the same evening: 30 pictures a
second, none lost or skipped, no hand over 2 cm by the times, pairing in
5 s. Open: a steady 2 to 3 cm between the drawn hand and the real one, at
rest too, cause not known (DESIGN.md, "Step 6's takes with the fix"); the
re-scan at 2 m; the hand mark, not yet agreed. The user left the offset
for later (2026-12-13) and put sound and depth next. Sound (2026-12-14):
the package takes the app's sound at Unity's audio listener, the link
carries it with its time, the phone writes it into the video file. One take
has it in the file, unbroken, with 30 pictures a second beside it; whether
it is in step with the picture is not judged, and how long after its stamp
the wearer hears a sound is not measured. The phone's Settings choose the
sound's source: headset, phone's microphone, or both (the default; the
user, 2026-12-14); one take with both has both in the file, unbroken; the
other two choices are tested on the Mac only. With both, the app's sound
was in the recording twice, 100 ms apart: the headset's audio delay,
measured. The headset now stamps a sound with the moment it is heard; one
take with it has no second copy (DESIGN.md, "Sound"). In that take the
pictures fell to 15 a second: the phone, hot, slowed its camera to 30 and
the app took every second frame. Key frames now go by time: one take on
the hot phone, camera at 30, has 30 pictures a second. One cause of the
heat is found and fixed in the core: the link's thread took a whole
processor core once iOS had taken its sockets (the app back from the
background); one run on the phone has it at rest. The video listener
dies silently there, so the app now tells the link to make its sockets
again when it is back in front: built, not yet run on the phone. Heat
without that fault is not explained; the user left it there (2026-12-14)
(DESIGN.md, "Traps already paid for"). Depth (the wearer in front of
content behind them) is started: the first experiment (2026-12-14) shows
the phone gives the person mask and the scene's depth with the camera
still at 60 frames a second, for about a tenth of a processor core, at
256 by 192. A take with people drawn in front by the mask alone "in
general works"; the user's rules from it (2026-12-14): depth decides
which is in front, and the headset's drawn hands are never hidden.
Measured the same day: the headset's encoder carries the content's
distance in an empty part of the frame, right to a level (2.2 cm), and
the package reads it in both render pipelines at no cost the bench shows.
Built on that: the phone asks for distances, the headset sends them, the
phone lets depth decide by a rule in the core (PROTOCOL.md, "Distances").
Four takes the same day: nothing real ever showed in front of content.
Two causes, both measured. The phone handed Core Image the distances as
an image of nothing (the iPhone's decoder pads its rows, the Mac's does
not), so the rule did nothing: mended 2026-12-15 and checked on the phone
with a stand-in headset. And Meta's drawn hand is see-through but writes
depth, so its distance took the cube's place: distances are now the
solid content's alone, proven on the desk in both pipelines, at about
2.6 late frames a second in URP (open). One take with both (2026-12-15):
a real hand before the cubes covers them, a cube before the arm covers
it, 29.5 pictures a second; the hand's edge is in steps. The core's
margin (10 cm) is too large; 2 cm, chosen in Settings, worked
(DESIGN.md, "Depth"). The user changed the second rule (2026-12-15): the
headset's drawn hands are in the picture or not by a choice in the
phone's Settings, out unless chosen. Built (the phone asks, the package
keeps Meta's hand components from drawing in the phone's view only);
on the desk (2026-12-15) stand-ins for hands are in the picture when
the phone does not ask and out of it when it does, and the wearer's
display keeps them. One take (2026-12-15) with Meta's Interaction SDK
hands: none in the video, the real hand alone, by the user's word and
three stills (DESIGN.md, "The headset's drawn hands, out of the
picture").
Nothing in `spikes/` is product code.

## Read before working

1. [docs/PLAN.md](docs/PLAN.md): the goal, what is decided, the steps of the
   first release and the check that ends each one.
2. [docs/DESIGN.md](docs/DESIGN.md): what to build, with the numbers the spikes
   measured and the traps they found. Marks what is proven and what is only
   proposed.
3. [docs/PROTOCOL.md](docs/PROTOCOL.md): what the two devices say to each other.
4. [docs/DEVELOPING.md](docs/DEVELOPING.md): building, running and testing, with
   and without the devices.
5. `CLAUDE.local.md`, if it exists: this machine's device identifiers and
   addresses. Not committed.

`spikes/FINDINGS.md` has every result. `spikes/05-hardware-encode/` is the
working reference for both devices.

## Decided. Do not reopen or propose again

- The QR code is read at pairing only. It is never used to track the phone
  during a take.
- Two modes. Still (pair once, film from one area, scan again to re-sync) is
  the first release. Moving (continuous correction) comes later.
- The video comes from the phone's back camera only. Never the front one.
- No extra hardware: no controller held to the phone, no printed markers.
- Installing the plugin is the whole integration. The developer edits no scene
  and writes no code.
- The portable logic is one C++17 library with a C API. Wrappers stay thin.
- The core knows no engine and no device. One convention inside and at its
  C API (right-handed, y up: OpenXR's); a left-handed engine converts in its
  wrapper. What depends on a headset's tracker is a profile or an adapter,
  never a constant in the core. DESIGN.md, "Conventions".
- Spike code is reference, never promoted. Rewrite it.
- Use the newest Unity (6000.5).
- The phone app is native on each phone: Swift and SwiftUI on the iPhone,
  Kotlin and Compose on Android later. Not Expo or React Native.

## How to work here

- **Prove, then build.** Anything not yet measured gets the smallest experiment
  that gives a number, before anything is built on it. DESIGN.md lists the
  known unknowns.
- **No hard-coded numbers** where the value can be asked for: the lens comes
  from the phone, row strides from the encoder, sizes from settings. Thresholds
  that were measured are named constants, in one place, with where they came
  from.
- **Check on the real thing** before calling something working, and say plainly
  what was not tested. A pass is a number against a pass mark written down
  beforehand.
- **Test without the user first.** Log replay, the stand-ins and the bench need
  nobody in the headset. A real take costs the user minutes: batch the
  questions, and say exactly what to do in the take.
- **Meta's APIs change.** Check the current documentation (the `metavr` tools)
  before using or recommending one. Do not go by memory.
- **The headset's permission prompts belong to the wearer.** Never grant them
  through adb.
- **Leave the devices as found.** Restore the headset's wear sensor after a
  desk test, stop test apps, kill leftover stand-ins.
- **A blocked or refused command is an answer.** Do not find another way to do
  the same thing; say what happened.
- **Private:** the user's name, email, device identifiers and network
  addresses, and the stills from takes (they show the user and their room).
  None of it goes to outside services or into committed files other than the
  existing captures.

## Writing

Docs and comments in this repository use plain words and short sentences.
State numbers with where they came from. Mark what is proven and what is
proposed. When a decision changes, change the page that states it.

## Commits

Follow [CONTRIBUTING.md](CONTRIBUTING.md):

- Format: `<type>(<scope>): <subject>`, imperative, lower-case start, no full stop.
- Short and focused: one logical change, header under 72 characters, body only
  when needed.
- No `Co-Authored-By` lines for AI assistants and no "generated with" footers,
  in commits or pull requests.
- Commit or push only when the user asks.
