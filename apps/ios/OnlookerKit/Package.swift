// swift-tools-version: 6.2
// The iPhone app's code that is not interface: the core's C API in Swift
// (OnlookerCore) and the app's logic on top of it (OnlookerKit). Both build
// and test on the Mac, with nothing attached:
//
//   apps/ios/scripts/build_core.sh      # once, and after any change in core/
//   cd apps/ios/OnlookerKit && swift test
import PackageDescription

let package = Package(
    name: "OnlookerKit",
    platforms: [.iOS(.v26), .macOS(.v26)],
    products: [
        .library(name: "OnlookerCore", targets: ["OnlookerCore"]),
        .library(name: "OnlookerKit", targets: ["OnlookerKit"]),
    ],
    targets: [
        // libonlooker (core/), built by apps/ios/scripts/build_core.sh.
        .binaryTarget(name: "COnlooker", path: "Frameworks/COnlooker.xcframework"),
        .target(
            name: "OnlookerCore",
            dependencies: ["COnlooker"],
            linkerSettings: [
                .linkedLibrary("c++"),
                .linkedFramework("VideoToolbox"),
                .linkedFramework("CoreMedia"),
                .linkedFramework("CoreVideo"),
            ]
        ),
        .target(name: "OnlookerKit", dependencies: ["OnlookerCore"]),
        .testTarget(name: "OnlookerCoreTests", dependencies: ["OnlookerCore"]),
        .testTarget(name: "OnlookerKitTests", dependencies: ["OnlookerKit"]),
    ],
    swiftLanguageModes: [.v6]
)
