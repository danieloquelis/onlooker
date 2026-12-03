# Onlooker

Film someone wearing an XR headset with an ordinary camera and see the digital
content in the shot, from the camera's point of view, in real time.

First-person captures show what the wearer sees. Onlooker shows what everyone
else in the room would see if they could: the person, the room, and the virtual
objects around them.

## Status

Pre-alpha. Nothing usable yet. The project is in its spike phase: small
throwaway experiments that prove the risky parts before the real code starts.
See [docs/PLAN.md](docs/PLAN.md).

First target: Meta Quest 3 with Unity, filmed by an iPhone.

## How it will work

1. Install the Onlooker plugin in your engine project. No scene changes, no code.
2. Open the Onlooker app on a phone and point the headset at the QR code it shows.
3. The phone shows, records and can send to a screen the live shot with your
   app's content in it.

## Repository layout

| Path | What | State |
|---|---|---|
| `core/` | Portable C++ library with a C API: pairing, clock sync, alignment, video, transport | Starts after the spikes |
| `plugins/unity/` | Unity package | Starts after the spikes |
| `apps/ios/` | iPhone capture and compositing app | Starts after the spikes |
| `spikes/` | Throwaway experiments and their findings | Active |
| `docs/` | Plan and, later, the protocol specification | Active |

Planned later, added when work on them begins: `plugins/unreal/`,
`apps/android/`, `apps/desktop/`.

## License

MIT. See [LICENSE](LICENSE).
