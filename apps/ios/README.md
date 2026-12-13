# apps/ios

The Onlooker iPhone app. It films with the back camera, tracked by ARKit,
shows the pairing code, lays the headset's picture over the camera's, and
records videos and takes photos of the result. Swift 6 and SwiftUI, iOS 26.

What it looks like and why: [DESIGN.md](DESIGN.md). Building and testing:
[docs/DEVELOPING.md](../../docs/DEVELOPING.md), "The iPhone app".

## Layout

```
project.yml              the Xcode project, for xcodegen (the project is not committed)
scripts/
  build_core.sh          builds the core into OnlookerKit/Frameworks/COnlooker.xcframework
  make_glyphs.py         the line glyphs, from the mockups' paths
  make_app_icon.swift    the app icon
OnlookerKit/             a Swift package: everything that is not a screen
  Sources/OnlookerCore/  the core's C API in Swift: pairing code, phone link, decoder
  Sources/OnlookerKit/
    Tuning.swift         the measured numbers, in one place
    Pairing/             phone profiles, session key, local address, QR grid
    Camera/              CameraSource, and ARKit's
    Tracking/            tracking jumps (epochs)
    Picture/             key images, compositing, rendering
    Recording/           the video file
    Library/             photos and videos on the phone
    Session/             LiveSession: camera to headset to screen, and its status
  Tests/                 on the Mac, with the recorded headset stream
App/
  Sources/
    DesignSystem/        colours, type, the tile, glass, buttons
    Services/            permissions, this phone, preferences, the display, Photos
    Features/            one folder per screen: onboarding, pairing, camera, library, settings
    AppModel.swift       made once at launch; hands each screen what it needs
  Resources/             assets (glyphs, icon), Outfit, the string catalog
mockups/                 the design canvas's sources
```
