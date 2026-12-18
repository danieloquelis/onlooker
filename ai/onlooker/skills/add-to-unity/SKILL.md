---
name: add-to-unity
description: Adds Onlooker to a Meta Quest Unity app, so an iPhone can film the person wearing the headset with the app's content in the shot, live. Use when the user wants to film, record or show a Quest Unity app from a phone (third-person view, spectator view, mixed reality capture), or mentions Onlooker or dev.onlooker.unity.
---

# Onlooker in a Quest Unity app

Onlooker lets an iPhone film someone wearing a Meta Quest 3. The phone's
video shows the headset app's content in the shot, from the phone's point
of view, live. On the headset side it is one Unity package. Installing it
is the whole integration: no scene edits, no prefabs, no code.

Source and docs: https://github.com/danieloquelis/onlooker (MIT). You do not
need to clone it to install the package.

## 1. Check the project

Read these before changing anything. Stop and tell the user if a check
fails; do not work round it.

| Check | Where | Needed |
|---|---|---|
| Unity version | `ProjectSettings/ProjectVersion.txt` | 6000.0 or newer |
| Build target | Build Profiles, or `EditorUserBuildSettings` | Android (Meta Quest), ARM64 |
| Meta's camera rig | the scenes (`grep -l OVRCameraRig Assets -r --include=*.unity`), or a prefab that holds one | `OVRCameraRig`. An app on Unity's XR Origin without Meta's rig is not supported |
| Render pipeline | `ProjectSettings/GraphicsSettings.asset` | URP or the built-in pipeline |
| Meta packages | `Packages/manifest.json` | Any. The package depends on `com.meta.xr.sdk.core` 210.0.0, `com.meta.xr.mrutilitykit` 210.0.0 and `com.unity.render-pipelines.universal` 17.0.4, and Unity resolves the highest version asked for. If the project has older ones, installing raises them: tell the user first |
| git | `git --version` | Unity fetches Git URL packages with the machine's git |

## 2. Install

Add one line to `dependencies` in `Packages/manifest.json`:

```json
"dev.onlooker.unity": "https://github.com/danieloquelis/onlooker.git#upm"
```

Or, in the editor: Window > Package Manager > + > Add package from git URL,
with the same URL.

`#upm` is the branch that holds the newest release. Unity writes the commit
it fetched into `Packages/packages-lock.json`, so the project stays on that
release until it is updated. To stay on one release by name, use its tag,
`#upm/v<version>`; the tags are listed by:

```sh
git ls-remote --tags https://github.com/danieloquelis/onlooker.git 'upm/*'
```

Never `#main` or a plain `#v...` tag: those are the source tree, without
the native library the package needs.

Nothing else in the project changes. Do not add a component, prefab or
script for Onlooker; the package starts itself.

## 3. Build

- Tick **Development Build**. The package runs in development builds only;
  a release build leaves it out on purpose.
- Build and run on the Quest 3 as usual.
- Before each Android build the package turns on Anchor support and Scene
  support (Supported, not Required) in Meta's project settings, and Meta's
  own build step then writes the `USE_ANCHOR_API` and `USE_SCENE`
  permissions. That change to Meta's settings is expected. `INTERNET`
  comes from the package's own manifest.

## 4. Film

Tell the user, as one short list:

1. On the headset: start the app. The wearer allows the Spatial Data
   prompt (it is needed to read the pairing code). Never grant it through
   adb: it is the wearer's choice.
2. On an iPhone 15 Pro or newer, on the same Wi-Fi: open the Onlooker
   app. It is not in the App Store yet; it is built from `apps/ios` in the
   repository (that part does need a clone and Xcode; see
   `apps/ios/README.md`).
3. The phone shows a code. Hold the phone still, about a metre in front of
   the headset, screen to the wearer, until it says paired (a few seconds).
4. Film. The phone records video with sound, and takes photos. To re-sync
   after carrying the phone far, show the code again from the phone.

The phone's Settings choose: where the sound comes from (headset, phone,
both), whether people appear in front of content behind them (by depth),
and whether the headset's drawn hands are in the picture (hidden by
default).

## 5. Check it runs

Every line the package logs starts with `Onlooker:`.

```sh
adb logcat -s Unity | grep "Onlooker:"
```

In order, a working start shows: `core <version>`; `QR codes: ...` (MR
Utility Kit borrowed from the app or added for the pairing); once the code
is seen, `pairing with the phone at <address>`, `phone <model>: lens ...`,
`paired: heading ...`; then `picture 1440x1080 at 30 a second ...` and
`encoder ...`.

## When it does not work

| What you see | Likely cause |
|---|---|
| No `Onlooker:` lines at all | Not a development build |
| Lines stop before `pairing with the phone` | The Spatial Data permission was refused (the headset's app permissions), the phone is on another network, or the code is not in the headset's view |
| Both apps run, the phone never pairs, and its screen says "Headset needs an update" (its take log, written when the app is started with `-takeLog YES`, counts `oldVersion` in its `link` lines) | The headset's package speaks an older protocol version: update the package, or the phone app |
| The app does not start, nothing in its log | A system dialog (Guardian, a permission prompt) is open on the headset |
| The whole picture is opaque on the phone | An effect in the app writes alpha 1 over the frame |
| Drawn hands still in the picture with "hidden" chosen | The app draws its hands its own way; only Meta's hand components are known |
| No app sound in the recording | The app plays sound through FMOD or Wwise; only Unity's audio is taken |
| `no room anchor` or `the room anchor was not saved` | Anchor support is off or failed; pairing works, but a restart needs a new scan |

## Update or remove

- Update: in the Package Manager, "Add package from git URL" with the same
  URL again; Unity fetches the newest release. With a `upm/v...` tag, change
  it to the newer one in `Packages/manifest.json`. The phone app and the package must speak the same protocol
  version; their own version numbers are independent.
- Remove: delete the line. The package leaves nothing in the scenes. The
  Anchor and Scene support it turned on in Meta's settings stay on; turn
  them off there if the app does not need them.

## Limits of this version

One phone at a time, iPhones from the 15 Pro on, the Quest 3 only, the still
mode (pair near where you film; a carried phone drifts until the code is
shown again), IPv4 on one Wi-Fi.

## More

- How it works: https://github.com/danieloquelis/onlooker/blob/main/docs/DESIGN.md
- The wire protocol: https://github.com/danieloquelis/onlooker/blob/main/docs/PROTOCOL.md
- Building and testing: https://github.com/danieloquelis/onlooker/blob/main/docs/DEVELOPING.md
- Roadmap and known limits: https://github.com/danieloquelis/onlooker/blob/main/docs/ROADMAP.md
