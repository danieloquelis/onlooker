#!/bin/sh
# Builds the core as the shared library the package loads on the Quest and
# puts it in the package (Runtime/Plugins/Android/arm64-v8a/libonlooker.so).
#
#   plugins/unity/build_native.sh [path to Unity's NDK]
#
# The NDK defaults to the one inside Unity 6000.5.2f1 (r27c).
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
ndk=${1:-/Applications/Unity/Hub/Editor/6000.5.2f1/PlaybackEngines/AndroidPlayer/NDK}
build="$root/core/build-android-shared"

cmake -S "$root/core" -B "$build" -Wno-deprecated -DONLOOKER_TESTS=OFF -DONLOOKER_SHARED=ON \
    -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-32 -DANDROID_STL=c++_static >/dev/null
cmake --build "$build" -j 8

strip=$(ls "$ndk"/toolchains/llvm/prebuilt/*/bin/llvm-strip | head -1)
"$strip" --strip-unneeded -o "$here/Runtime/Plugins/Android/arm64-v8a/libonlooker.so" "$build/libonlooker.so"
ls -l "$here/Runtime/Plugins/Android/arm64-v8a/libonlooker.so"
