<div align="center">

<img src="docs/assets/banner.jpg" alt="Onlooker: film an XR demo with your phone" width="100%">

<br>

[![Download on the App Store](https://img.shields.io/badge/App_Store-download-5B45F0?style=flat-square&labelColor=15141B&logo=apple&logoColor=white)](https://apps.apple.com/app/id6848907657)
[![License: MIT](https://img.shields.io/badge/license-MIT-5B45F0?style=flat-square&labelColor=15141B)](LICENSE)
[![Latest version](https://img.shields.io/github/v/tag/danieloquelis/onlooker?filter=v*&sort=semver&label=version&style=flat-square&color=5B45F0&labelColor=15141B)](https://github.com/danieloquelis/onlooker/releases)
[![Unity 6000.0+](https://img.shields.io/badge/Unity-6000.0%2B-5B45F0?style=flat-square&labelColor=15141B&logo=unity&logoColor=white)](plugins/unity/README.md)

</div>

<br>

Onlooker lets you film someone wearing an XR headset with a phone, and puts what
the headset is showing into the video in realtime. The virtual content appears in the
room next to the person, seen from where the phone is.

<img src="docs/assets/onlooker.gif" alt="The headset's view next to the iPhone's: the phone films the wearer, with the virtual bottle in their hand and the plant on the desk" width="100%">

I built this because XR demos always have the same first-person point of view.
It hides the other side of the experience: the person living it.

It is built to be device agnostic. The core is one C++17 library with a C API
that knows no engine and no device. A new headset needs an adapter and a
measured profile, and the core does not change. What runs today is one headset,
one engine and one phone:

| | Works in 0.1 | Planned |
|---|---|---|
| Headset | Meta Quest 3 | Pico, Android XR |
| Engine | Unity 6000.0+ | Unreal |
| Phone | iPhone 15 Pro and newer | Android |

Version 0.1 is an alpha. Its limits and what comes next are in
[docs/ROADMAP.md](docs/ROADMAP.md).

## How to use it

1. In your Unity project (Unity 6000.0 or newer, a Meta Quest app with Meta's
   camera rig), open the Package Manager, choose "Add package from git URL" and
   give it `https://github.com/danieloquelis/onlooker.git#upm`, the newest
   release. No scene changes, no code. Build a development build for the Quest 3 and start it.
2. Install Onlooker on an iPhone
   [from the App Store](https://apps.apple.com/app/id6848907657) and open it. It
   shows a code.
3. Hold the phone still about a metre in front of the headset, screen to the
   wearer, until it says paired. The phone then shows and records the live shot
   with your app's content in it.

### With an AI coding agent

A skill tells the agent how to add Onlooker to your Unity project, build it and
check it runs. In Claude Code:

```
/plugin install onlooker --marketplace danieloquelis/onlooker
```

Other agents: [`ai/onlooker`](ai/onlooker/README.md).

## Repository layout

| Path | What |
|---|---|
| `core/` | Portable C++ library with a C API: pairing, clock sync, alignment, video, sound, the encrypted link |
| `plugins/unity/` | Unity package |
| `apps/ios/` | iPhone capture and compositing app |
| `docs/` | How it works, the protocol, the developer guide, the roadmap |
| `ai/onlooker/` | A skill for AI coding agents |

## Contributing

Start with [docs/DEVELOPING.md](docs/DEVELOPING.md) and
[CONTRIBUTING.md](CONTRIBUTING.md). Much of the testing needs no headset: the
core's tests, log replay and the two stand-ins run on a Mac.

## License

MIT. See [LICENSE](LICENSE).
