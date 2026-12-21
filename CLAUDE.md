# Onlooker

A phone films someone wearing an XR headset, and the video shows the headset's
digital content in the shot, from the phone's point of view, live. Open source
(MIT). First target: Meta Quest 3 with Unity, filmed by an iPhone 15 Pro.

Version 0.1, alpha. Its limits and what comes next are in
[docs/ROADMAP.md](docs/ROADMAP.md).

## Where things are

| Path | What |
|---|---|
| `core/` | The portable part: one C++17 library behind a C API. Clock, pose history, alignment, control messages, the link, video packets, the decoder (Apple, Android) and encoder (Android), the stand-ins |
| `plugins/unity/` | The Unity package. `TestApp~/` is its test app and bench |
| `apps/ios/` | The iPhone app (Swift, SwiftUI) and its `OnlookerKit` package |
| `docs/` | How it works, the protocol, how to develop, the roadmap |
| `ai/onlooker/` | The skill for AI coding agents that add the package to an app, and its Claude Code plugin (`.claude-plugin/marketplace.json` at the root). Keep it true when the package's install, requirements or log lines change. Its `plugin.json` has no version: each commit on main is an update |

## Read before working

1. [docs/ROADMAP.md](docs/ROADMAP.md): the goal, the principles, what
   version 0.1 does and does not, and what comes next.
2. [docs/DESIGN.md](docs/DESIGN.md): how it works, part by part, and the
   things that have caught people out.
3. [docs/PROTOCOL.md](docs/PROTOCOL.md): what the two devices say to each other.
4. [docs/DEVELOPING.md](docs/DEVELOPING.md): building, running and testing, with
   and without the devices.
5. `CLAUDE.local.md`, if it exists: this machine's devices, addresses and
   notes. Not committed.

The tests' recordings from the real devices are in `core/tests/data/`.

## Decided. Do not reopen or propose again

- The QR code is read at pairing only. It is never used to track the phone
  during a take.
- Two modes. Still (pair once, film from one area, scan again to re-sync) is
  what version 0.1 does. Moving (continuous correction) comes later.
- The video comes from the phone's back camera only. Never the front one.
- No extra hardware: no controller held to the phone, no printed markers.
- Installing the plugin is the whole integration. The developer edits no scene
  and writes no code.
- The portable logic is one C++17 library with a C API. Wrappers stay thin.
- The core knows no engine and no device. One convention inside and at its
  C API (right-handed, y up: OpenXR's); a left-handed engine converts in its
  wrapper. What depends on a headset's tracker is a profile or an adapter,
  never a constant in the core. DESIGN.md, "Conventions".
- Develop on the newest Unity (6000.5). The package's minimum is 6000.0, the
  line Meta's samples use; keep it installable there.
- The phone app is native on each phone: Swift and SwiftUI on the iPhone,
  Kotlin and Compose on Android. Not Expo or React Native.
- The phone app and the package are versioned apart. Only the protocol
  version must match (PROTOCOL.md).

## How to work here

- **Prove, then build.** Anything not yet measured gets the smallest experiment
  that gives a number, before anything is built on it. DESIGN.md lists the
  known unknowns.
- **No hard-coded numbers** where the value can be asked for: the lens comes
  from the phone, row strides from the encoder, sizes from settings. Thresholds
  that were measured are named constants, in one place, with how they were
  measured. No timers deciding a state.
- **Check on the real thing** before calling something working, and say plainly
  what was not tested. A pass is a number against a pass mark written down
  beforehand.
- **Test without a person first.** The stand-ins, log replay and the bench
  need nobody in the headset. A real take costs the wearer minutes: batch the
  questions, and say exactly what to do in the take, as one short list.
- **Meta's APIs change.** Check the current documentation (Meta's `metavr`
  tools) before using or recommending one. Do not go by memory.
- **The headset's permission prompts belong to the wearer.** Never grant them
  through adb.
- **Ask before installing or launching on a device.** Someone may be using it.
- **Leave the devices as found.** Restore the headset's wear sensor after a
  desk test, stop test apps, kill leftover stand-ins.
- **A blocked or refused command is an answer.** Do not find another way to do
  the same thing; say what happened.
- **Private:** names, emails, device identifiers and network addresses, and
  stills or video from takes (they show a person and their room). None of it
  goes to outside services or into committed files. The recordings already in
  `core/tests/data/` are the exception.

## Traps

- The iPhone's video decoder pads its rows and the Mac's does not. A test that
  passes on the Mac can fail on the phone: read strides, never assume them.
- C# does not check the package's declarations against the core's header. A
  changed argument list builds and then crashes the headset app. Change both
  together.

## Writing

Docs and comments use plain words and short sentences. They describe what
the code does now. What is not built, or not confirmed by the code or a
test, stays out. No history in them: no spikes, no build steps, no dates of
decisions, no "who decided". When the code changes, change the page that
describes it.

## Commits

Follow [CONTRIBUTING.md](CONTRIBUTING.md):

- Format: `<type>(<scope>): <subject>`, imperative, lower-case start, no full stop.
- Short and focused: one logical change, header under 72 characters, body only
  when needed.
- No `Co-Authored-By` lines for AI assistants and no "generated with" footers,
  in commits or pull requests.
- Commit or push only when asked.
