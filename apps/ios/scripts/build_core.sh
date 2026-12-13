#!/bin/sh
# Builds the core (core/, C++17) for the iPhone app: one static library per
# platform, wrapped as COnlooker.xcframework inside the OnlookerKit package,
# which git ignores. Slices: iPhone, iPhone simulator, and the Mac, where the
# package's tests run (swift test).
#
#   apps/ios/scripts/build_core.sh            # from anywhere
#
# Run it again after any change in core/.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../../.." && pwd)
work="$root/core/build-apple"
out="$here/../OnlookerKit/Frameworks/COnlooker.xcframework"
ios_min=26.0
mac_min=26.0

build() {   # <name> <cmake platform arguments...>
    name=$1; shift
    cmake -S "$root/core" -B "$work/$name" -DONLOOKER_TESTS=OFF -DCMAKE_BUILD_TYPE=Release "$@" > "$work/$name.log"
    cmake --build "$work/$name" --target onlooker -j 8 >> "$work/$name.log"
}

mkdir -p "$work"
build ios -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
    -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$ios_min
build simulator -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphonesimulator \
    -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$ios_min
build mac -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$mac_min

# The headers Swift imports: the C API and a module map naming it COnlooker.
headers="$work/headers"
rm -rf "$headers"
mkdir -p "$headers"
cp "$root/core/include/onlooker/onlooker.h" "$headers/"
cat > "$headers/module.modulemap" <<'MAP'
module COnlooker {
    header "onlooker.h"
    link "c++"
    export *
}
MAP

rm -rf "$out"
xcodebuild -create-xcframework \
    -library "$work/ios/libonlooker.a" -headers "$headers" \
    -library "$work/simulator/libonlooker.a" -headers "$headers" \
    -library "$work/mac/libonlooker.a" -headers "$headers" \
    -output "$out" > "$work/xcframework.log"
echo "built $out"
