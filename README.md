# Onlooker

Film someone wearing an XR headset with an ordinary camera and see the digital
content in the shot, from the camera's point of view, in real time.

First-person captures show what the wearer sees. Onlooker shows what everyone
else in the room would see if they could: the person, the room, and the virtual
objects around them.

## Status

Version 0.1, alpha: Meta Quest 3 with Unity, filmed by an iPhone 15 Pro.
What it does, its limits and what comes next: [docs/ROADMAP.md](docs/ROADMAP.md).

## How it works

1. In your Unity project (Unity 6000.0 or newer, a Meta Quest app with
   Meta's camera rig), open the Package Manager, choose "Add package from
   git URL" and give it
   `https://github.com/danieloquelis/onlooker.git#upm/v0.1.0`. No scene
   changes, no code. Build a development build for the Quest 3 and start
   it.
2. Open the Onlooker app on an iPhone. It is not in the App Store yet:
   build it from [`apps/ios`](apps/ios/README.md). It shows a code.
3. Hold the phone still about a metre in front of the headset, screen to
   the wearer, until it says paired. The phone then shows and records the
   live shot with your app's content in it.

## With an AI coding agent

A skill tells the agent how to add Onlooker to your Unity project, build
it and check it runs. In Claude Code:

```
/plugin install onlooker --marketplace danieloquelis/onlooker
```

Other agents: [`ai/onlooker`](ai/onlooker/README.md).

## Repository layout

| Path | What | State |
|---|---|---|
| `core/` | Portable C++ library with a C API: pairing, clock sync, alignment, video, sound, the encrypted link | Built and tested on the Mac and on both devices |
| `plugins/unity/` | Unity package | Installs by Git URL and works with no edits, in Meta's MR Utility Kit sample too |
| `apps/ios/` | iPhone capture and compositing app | Pairs, shows 30 pictures a second, records with sound, takes photos |
| `docs/` | How it works, the protocol, the developer guide, the roadmap | |
| `ai/onlooker/` | A skill for AI coding agents: adding the package to a Unity app | |

Planned later, added when work on them begins: `plugins/unreal/`,
`apps/android/`, `apps/desktop/`.

## Contributing

Start with [docs/DEVELOPING.md](docs/DEVELOPING.md) and
[CONTRIBUTING.md](CONTRIBUTING.md). Much of the testing needs no headset:
the core's tests, log replay and the two stand-ins run on a Mac.

## License

MIT. See [LICENSE](LICENSE).
