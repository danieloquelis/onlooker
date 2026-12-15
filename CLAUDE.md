# Onlooker

A phone films someone wearing an XR headset, and the video shows the headset's
digital content in the shot, from the phone's point of view, live. Open source
(MIT). First target: Meta Quest 3 with Unity, filmed by an iPhone 15 Pro.

**State, 2026-12-15.** The five spikes are done and the gate is passed.
The product is being built. PLAN.md has the steps; DESIGN.md has every
number.

- **Steps 1 to 5 of the first release: passed.** `core/` has the portable
  part behind its C API (clock, pose history, alignment, control
  messages, video packets), the decoder for Apple, the encoder for the
  Quest 3, the link and the stand-ins. The Unity package starts by itself
  in an app with no scene changes. The iPhone app pairs, shows 30
  pictures a second, records and takes photos. Known and not fixed: the
  headset app runs at about 25 frames a second against a stand-in
  (DESIGN.md, "Link"); 120 Hz costs about 4 late frames a second, from
  the readback.
- **Step 6 (one take together): open.** A picture carries the moment it
  shows and the phone matches by it (DESIGN.md, "How one frame
  travels"). Takes since have 30 pictures a second, none lost, and no
  hand over 2 cm by the times. Open: the re-scan at 2 m, never done; a
  steady 2 to 3 cm between the drawn hand and the real one, cause not
  known, left by the user (2026-12-13); the hand mark, not agreed;
  pairing took 20.9 s in the last take (2026-12-15) against the mark of
  8 s (5 to 7 s in earlier takes), not looked into.
- **Sound: done** (2026-12-14; DESIGN.md, "Sound"). The package takes the
  app's sound at Unity's audio listener, the link carries it with its
  time, the phone writes it into the video file. The phone's Settings
  choose the source: headset, phone's microphone, or both (the default).
  The headset stamps a sound with the moment it is heard, so "both" has
  no second copy. Not judged: whether the sound is in step with the
  picture. Headset alone and phone alone are tested on the Mac only.
- **Depth: done, works in two takes** (2026-12-15; DESIGN.md, "Depth";
  PROTOCOL.md, "Distances"). The user's rule: depth decides which is in
  front. The headset sends its solid content's distances in an empty
  part of the frame (2.2 cm a level). The phone shows a person in front
  of content only where its own depth is nearer by a margin; the rule is
  in the core. Off unless chosen in Settings ("People in front", By
  depth), and a change needs the app opened again. Open: the core's
  margin is 10 cm, too large, and the 2 cm that worked in both takes is
  only a choice in Settings; the hand's edge is in steps (the phone's
  mask and depth are 256 by 192); URP costs about 2.6 late frames a
  second.
- **The headset's drawn hands: out of the picture by choice**
  (2026-12-15; DESIGN.md, "The headset's drawn hands, out of the
  picture"). The user changed their rule that drawn hands are never
  hidden. "Headset's hands" in the phone's Settings, Hidden unless
  chosen; the phone asks (`noh`), and the package keeps Meta's hand
  components from drawing in the phone's view only. The wearer keeps
  them. One take works. Not tested: URP, the core SDK's own hand prefab,
  a change of the choice in mid take on the devices.
- **Heat on the phone: partly explained** (DESIGN.md, "Traps already
  paid for"). The link's thread took a whole processor core once iOS had
  taken its sockets: fixed in the core. The app tells the link to make
  its sockets again when it is back in front: built, not yet run on the
  phone. Heat without that fault is not explained; the user left it
  (2026-12-14). A hot phone slows its camera to 30; key frames go by
  time, so 30 pictures a second hold.
- **Two traps from the depth work.** The iPhone's decoder pads its rows
  and the Mac's does not: a test that passes on the Mac can fail on the
  phone (four takes lost to it). C# does not check the package's
  declarations against the core's header: a changed argument list
  crashed the headset app (2026-12-15).

- **Step 7 (protocol version 1): passed on the devices** (2026-12-15;
  PROTOCOL.md, "Version 1"). Encrypted with
  keys made from the QR's `k`; each side keeps its pairing and comes back
  after a restart without a scan (the headset by its saved room anchor,
  the phone by its saved ARKit map); lost and `bye` on both sides. The
  stand-ins and the package's test run share `ONLOOKER_STAND_IN_KEY`; the
  iPhone app takes it with `-standInKey YES`. On the devices (2026-12-15):
  the key keeps a stranger out, and the headset comes back after a kill
  without a scan. The phone coming back failed there (wrong states, a
  loading mark for good) and was built again the same day: the headset's
  ping says which world it is lined up with (`pw`) and whether it draws
  (`dr`), and the phone shows one stage that the core works out
  (PROTOCOL.md, "What the phone shows"). One take with that build works:
  the phone's app opened again shows the pictures at 2.04 s, no scan, and
  the code never showed. Not tried on the devices: the app opened in
  another room and "Pair again" under the loading mark, a first pairing
  from the code with this build, more than 3 s in the background, a
  headset that drops its pairing. Not known: why ARKit did not find a kept
  map in 3 of 7 starts with the first build (2 of 2 found with this one).
  `docs/bugs/step7-coming-back.md` has all of it.

- **Step 8 (installed, not coded): passed** (2026-12-15; DESIGN.md,
  "Installed, not coded"). A version tag makes a release: CI builds the
  core and puts the package on the `upm` branch, and developers add
  `https://github.com/danieloquelis/onlooker.git#upm/v0.1.0`. Main keeps no
  binaries. The package's minimum is now Unity 6000.0 (URP 17.0.4), the
  line Meta's samples use; we still develop on 6000.5. In Meta's MR
  Utility Kit sample, with no other change: pairing in 5.5 s, the content
  in the shot, but 29.6 pictures a second against the test app's 30.00,
  not looked into.

Next, by the plan: what step 7's take did not try, the 29.6 a second in
Meta's sample, and step 6's open points (and a take judge, since
`tools/` is gone) when the user comes back to them.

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

`docs/FINDINGS.md` has every spike's result. The spikes' code was removed
on 2026-12-15 and taken out of the history; three of their recordings stay
in `core/tests/data/` for the tests. `tools/` (`take.py`, `sound_echo.py`,
the take judges) went the same day: step 6 needs a judge again.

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
