# plugins/unity

The Onlooker Unity package. Developers install a release, which carries
the core library: in the Package Manager, "Add package from git URL",
`https://github.com/danieloquelis/onlooker.git#upm/v0.1.0`. This folder is
the package's source; the release workflow builds the library and puts the
package on the `upm` branch (docs/DEVELOPING.md, "Releasing the Unity
package").

Installing it is the whole integration: it starts itself in development
builds, turns on what it needs in Meta's project settings at build time, and
needs no scene or code changes.

**State, 2026-12-12:** step 4 of [the plan](../../docs/PLAN.md). Runs on the
Quest 3: starts by itself, pairs, sends the picture, and costs no more than
spike 5 did. Checked in a URP app (HDR, post-processing, a renderer feature)
and a built-in pipeline one, with passthrough holes, at 72, 90 and 120 Hz;
at 120 Hz it costs about 4 late frames a second. What is proven and what is
not is in [the design](../../docs/DESIGN.md), "Unity package".

## What it needs from the app

- Unity 6000.0 or newer (developed on 6000.5; tried on 6000.0.73f1 in
  Meta's MR Utility Kit sample), the Universal Render Pipeline (the
  built-in pipeline also works, but is not what the first release is
  tested for), Android, the Meta XR Core SDK
  and an `OVRCameraRig` in the scene. MR Utility Kit, which reads the QR
  code, needs the rig; an app built on Unity's XR Origin without Meta's rig
  is not supported yet.
- A development build. Release builds leave the package out.

## Layout

| Path | What |
|---|---|
| `Runtime/Session.cs` | Starts itself, pairs, feeds the core each frame |
| `Runtime/QrSource.cs` | QR readings from MR Utility Kit, the app's or its own |
| `Runtime/ExtraView.cs` | The phone's view: render, pack, read back, encode, send |
| `Runtime/Space.cs` | Unity's convention to the core's and back |
| `Runtime/Native.cs` | The core's C API |
| `Runtime/Tuning.cs` | Every number, with where it came from |
| `Runtime/Resources/OnlookerPack.shader` | Packs colour and alpha into one video frame |
| `Runtime/Plugins/Android/arm64-v8a/libonlooker.so` | The core, built by `build_native.sh` |
| `Runtime/Plugins/Android/Onlooker.androidlib` | The network permission |
| `Editor/BuildSetup.cs` | Anchor and Scene support in Meta's settings |
| `TestApp~/` | The test app's setup; Unity does not import folders ending in `~` |
| `pack_release.sh` | The package as released, without the test app and the build scripts |

## Building the core library

```sh
plugins/unity/build_native.sh
```

## Testing

The test app is a project made by Meta's own setup tool, with this package
added and nothing of Onlooker's in its scene. It lives in `build/unity-test`,
which git ignores; [DEVELOPING.md](../../docs/DEVELOPING.md) has the steps.
