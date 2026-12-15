# Onlooker

Film someone wearing an XR headset with an ordinary camera and see the digital
content in the shot, from the camera's point of view, in real time.

First-person captures show what the wearer sees. Onlooker shows what everyone
else in the room would see if they could: the person, the room, and the virtual
objects around them.

## Status

Alpha, first release under way: Meta Quest 3 with Unity, filmed by an
iPhone. See [docs/PLAN.md](docs/PLAN.md).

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

## Repository layout

| Path | What | State |
|---|---|---|
| `core/` | Portable C++ library with a C API: pairing, clock sync, alignment, video, transport | Pairing, alignment and the video decoder built and tested on the Mac; the Android encoder passes its check on the Quest 3; the link and stand-ins built, tested on the Mac and against both devices |
| `plugins/unity/` | Unity package | Installs by Git URL into Meta's MR Utility Kit sample and works there with no edits (2026-12-15) |
| `apps/ios/` | iPhone capture and compositing app | Pairs, shows 30 pictures a second, records and takes photos |
| `docs/` | Plan, design, protocol, developer guide | Active |

Planned later, added when work on them begins: `plugins/unreal/`,
`apps/android/`, `apps/desktop/`.

## License

MIT. See [LICENSE](LICENSE).
