# Kaia for Android

The app is two parts:

* **libkaia.so** (`app/src/main/cpp`): the desktop's `Source/` (engine, loaders, `KaiaProcessor`)
  compiled with `KAIA_HEADLESS=1` (no JUCE GUI modules), JUCE 9.0.4 with the same patches
  (`cmake/PatchJuce.cmake`), plus `AudioHost` (Oboe/AAudio output, MIDI in through a lock-free
  FIFO), `MidiOut` (the Loop tab's MIDI out through AMidi), `JsonBridge` and `KaiaJni`.
* **The UI** (`app/src/main/java/io/github/singularity098/kaia`): Kotlin and Jetpack Compose.
  `engine/KaiaStore` mirrors the processor's state (JSON from `Native`) and polls the per-frame
  values; `midi/MidiController` connects Android MIDI devices; `ui/` holds the screens.

## Build

Needs JDK 17+, the Android SDK (platform 35, build-tools 35.0.0, NDK 27.2.12479018, CMake 3.22.1)
and `local.properties` with `sdk.dir=...` (or `ANDROID_HOME`).

```sh
cd android
./gradlew assembleRelease            # app/build/outputs/apk/release/Kaia-<version>-android-universal.apk
./gradlew assembleRelease -PkaiaAbis=arm64-v8a -PkaiaJuceDir=/path/to/JUCE   # faster local builds
```

JUCE is downloaded into `android/.cxx-deps/` on the first build (or `-PkaiaJuceDir=` a checkout;
patch it with `cmake -DJUCE_SOURCE_DIR=<dir> -P cmake/PatchJuce.cmake`). The version comes from
the top-level `CMakeLists.txt`; `-PkaiaVersion=` overrides the name, `-PkaiaBuildNumber=` sets the
version code (CI: the run number). Release builds are signed with the key in the environment
(`ANDROID_KEYSTORE_PATH`, `ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS`, `ANDROID_KEY_PASSWORD`;
CI decodes the `ANDROID_KEYSTORE_BASE64` secret), else with the debug key.

## Tests and screenshots (no device needed)

The JVM tests load a Linux build of libkaia (Oboe and AMidi replaced by stubs, plus hooks that pump
JUCE's message queue and render audio offline) and run the real app under Robolectric:
`EngineTest` checks the JNI bridge against the engine (loading the demo kit, pad and MIDI audio,
edits, loop, state save/restore, drum maps); `GestureTest` touches the pads, knobs and value boxes;
`PhoneScreenshots` and `TabletScreenshots` render every
screen with Roborazzi into `app/build/outputs/roborazzi/`. They need Python 3 with numpy
(`tools/make_demo_pack.py`) and are skipped without the host library.

```sh
cmake -S app/src/test/cpp -B /tmp/kaia-host -G Ninja -DKAIA_JUCE_DIR=/path/to/JUCE -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/kaia-host
./gradlew testDebugUnitTest -PkaiaHostLibDir=/tmp/kaia-host            # engine and gesture tests
./gradlew recordRoborazziDebug -PkaiaHostLibDir=/tmp/kaia-host         # screenshots
```

When Maven Central rate-limits Robolectric's Android jars, add
`-ProbolectricRepo=https://maven-central.storage-download.googleapis.com/maven2`.
