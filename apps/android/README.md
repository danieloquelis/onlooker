# apps/android

The Onlooker Android app. Kotlin and Compose. So far it is a shell: one
screen that loads the core through JNI and shows the core's version and the
protocol version it speaks.

The core has no video decoder for Android yet (`core/src/video/no_decoder.cpp`).

## Layout

```
settings.gradle.kts, build.gradle.kts   the Gradle project
gradle/libs.versions.toml               the versions of the plugins and libraries
app/
  build.gradle.kts                      the app: SDK levels, the NDK, the core's CMake build
  src/main/cpp/                         the core built from source, and its JNI wrapper
  src/main/kotlin/dev/onlooker/app/
    core/OnlookerCore.kt                the core's C API in Kotlin
    MainActivity.kt                     the one screen
```

## Building

Needs JDK 17 and an Android SDK with platform 36, build tools 36.0.0,
CMake 3.22.1 and NDK r27c (27.2.12479018). Unity 6000.x with Android build
support ships all of them.

`local.properties` (not committed) says where the SDK is:

```
sdk.dir=<the Android SDK>
```

```sh
cd apps/android
./gradlew assembleDebug        # app/build/outputs/apk/debug/app-debug.apk
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n dev.onlooker.app/.MainActivity
```

On Windows the NDK must be at a path without spaces: CMake calls `clang++`
by its short name there, and the link then leaves out the C++ library. A
long path to the repository breaks the native build too; give it a short
folder in `local.properties`:

```
onlooker.cxxDir=<a short folder>
```
