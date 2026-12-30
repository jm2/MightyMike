# How to build Mighty Mike

## The easy way: build.py (automated build script)

`build.py` can configure, build, and package the game from a fresh clone in a single command. It works on macOS, Windows, and Linux with Git, Python 3, CMake, and suitable C and C++ compilers installed.

```
git clone --recurse-submodules https://github.com/jm2/MightyMike.git
cd MightyMike
python3 build.py
```

With no step flags, `build.py` runs the complete pipeline, including packaging. To stop after compiling the executable, run:

```
python3 build.py --dependencies --configure --build
```

On Linux, `--deb` or `--rpm` packages the game as a native package instead of an AppImage.

On Windows, `build.py` lets CMake choose the newest installed Visual Studio, ignoring a `CMAKE_GENERATOR` environment variable that names another generator. To pick one, pass `-G "Visual Studio 18 2026"` (needs CMake 4.2+) or `-G "Visual Studio 17 2022"`.

If you already cloned without `--recurse-submodules`, populate the pinned source dependencies with:

```
git submodule update --init --recursive
```

The repository pins SDL3 and Pomme as submodules. The default build compiles the pinned `extern/SDL3` checkout on every platform, so it does not silently select a different system SDL release. When updating a gitlink, review the dependency's license files and keep `THIRD-PARTY-LICENSES.md` in sync.

The game version, name and bundle identifier live in `version.properties`; CMake, Gradle, the Apple projects and the release workflow all read them from there.

On the desktop the game draws through its own OpenGL framebuffer renderer (`-DMM_USE_GLRENDER=ON`, the default). Android, iOS and tvOS always use SDL's renderer instead (OpenGL ES 2 on Android, Metal on Apple devices); pass `-DMM_USE_GLRENDER=OFF` to try that path on the desktop.

If you want to build the game **manually** instead, the rest of this document describes how to do just that on each of the big 3 desktop operating systems.

## How to build the game manually on macOS

1. Install the prerequisites:
    - Xcode (preferably the latest version)
    - [CMake](https://formulae.brew.sh/formula/cmake) 3.21+ (installing via Homebrew is recommended)
1. Clone the repo **recursively**:
    ```
    git clone --recurse-submodules https://github.com/jm2/MightyMike.git
    cd MightyMike
    ```
1. Prep the Xcode project:
    ```
    cmake -G Xcode -S . -B build
    ```
1. Now you can open `build/MightyMike.xcodeproj` in Xcode, or you can just go ahead and build the game:
    ```
    cmake --build build --config RelWithDebInfo
    ```
1. The game gets built in `build/RelWithDebInfo/MightyMike.app`. Enjoy!

## How to build the game manually on Windows

1. Install the prerequisites:
    - Visual Studio 2026 with the C++ toolchain (Visual Studio 2022 also works: pass `-G "Visual Studio 17 2022"` instead)
    - [CMake](https://cmake.org/download/) 4.2+ (needed for the Visual Studio 2026 generator)
1. Clone the repo **recursively**:
    ```
    git clone --recurse-submodules https://github.com/jm2/MightyMike.git
    cd MightyMike
    ```
1. Prep the Visual Studio solution:
    ```
    cmake -G "Visual Studio 18 2026" -A x64 -S . -B build
    ```
1. Now you can open `build/MightyMike.sln` in Visual Studio, or you can just go ahead and build the game:
    ```
    cmake --build build --config Release
    ```
1. The game gets built in `build/Release/MightyMike.exe`. Enjoy!

## How to build the game manually on Linux et al.

1. Install the prerequisites from your package manager:
    - C17 and C++20 compilers
    - CMake 3.21+
    - `pkg-config`
    - OpenGL development libraries (e.g. "libgl1-mesa-dev" on Ubuntu)
1. Clone the repo **recursively**:
    ```
    git clone --recurse-submodules https://github.com/jm2/MightyMike.git
    cd MightyMike
    ```
1. Build the game:
    ```
    cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
    cmake --build build
    ```
    SDL3 is built from the `extern/SDL3` submodule by default. Distribution packagers can
    opt into an installed SDL with `-DBUILD_SDL_FROM_SOURCE=OFF`; the installed package
    must provide a compatible `SDL3Config.cmake`. The on-screen touch controls need SDL 3.4
    or newer (for its PNG loader); with an older system SDL they are turned off.
    If you'd like to enable runtime sanitizers, append `-DSANITIZE=1` to the **first** `cmake` call above.
1. The game gets built in `build/MightyMike`. Enjoy!

## How to build for mobile (iOS / tvOS / Android)

The mobile/TV builds are produced by dedicated scripts (they are **not** part of `build.py`). They target **sideloading / GitHub Releases**, not the App Store or Google Play. Every platform builds the same pinned `extern/SDL3` checkout. Updating SDL means moving that gitlink to a reviewed official SDL release tag and rebuilding every target.

### iOS / tvOS (macOS with Xcode 15+ required)

```
./build_ios.sh  simulator    # or: device
./build_tvos.sh simulator    # or: device
```

A device build can be packaged as a sideloadable **unsigned** artifact:

```
PACKAGE=1 CODE_SIGNING_ALLOWED=NO ./build_ios.sh  device   # -> MightyMike-<ver>-ios-unsigned.ipa
PACKAGE=1 CODE_SIGNING_ALLOWED=NO ./build_tvos.sh device   # -> MightyMike-<ver>-tvos-unsigned.zip
```

The unsigned `.ipa` / `.app` must be re-signed (AltStore / Sideloadly, or your own Apple ID in Xcode) before it will install on hardware. Both scripts check that the app draws with Metal and carries its game data. See [iOSBuild/README.md](iOSBuild/README.md) for the full walkthrough, manual CMake steps, and troubleshooting.

### Android (Android SDK + NDK 29.0.14206865 required)

```
./build_android.sh           # builds x86_64 + arm64-v8a, then assembles a debug APK
./build_android.sh run       # also installs + launches on a connected device/emulator
```

`JAVA_HOME`, `ANDROID_HOME`, and the pinned NDK are auto-detected from a standard Android Studio install; set them explicitly if the build can't find them. Both wrappers require Ninja and share the same CMake generator, so switching shells preserves compatible incremental builds. Windows users can run `build_android.ps1`, which enforces the same SDK/NDK and staging rules. Environment knobs: `ABIS="arm64-v8a"` limits which supported ABIs are built, `GRADLE_TASK=assembleRelease` selects a different Gradle assembly task, and `SKIP_GRADLE=1` provides a local native-only compile check. Pull-request CI assembles and lints both arm64-v8a Debug and x86_64 Release APKs.

The APK carries the game data as assets. On first launch (and after an update that changes them) the game copies them into its private storage, verified against a content hash generated at build time.

### Icons and banners

The Android launcher icons and TV banners, the iOS app icon, and the tvOS icons and Top Shelf images are generated from the game's own artwork by `python3 tools/make_platform_icons.py` (requires Pillow). The touch-control icon atlas, `Data/Images/touchcontrols.png`, is generated by `python3 tools/make_touch_atlas.py`.

## Touch controls

The touch layer (`src/Heart/TouchControls.c`) is platform-independent, so it works on touchscreen PCs as well as phones and tablets. It only reacts to direct touchscreens: trackpads, pens, gamepad touchpads, and mouse-emulated touches are ignored. The overlay shows up on the first touch and hides as soon as the keyboard, mouse or a gamepad is used, and it adapts to the current screen:

- **Menus:** a D-pad plus OK and Back buttons; tapping elsewhere on the screen skips title and story screens.
- **Gameplay:** a left stick to walk (fixed, or floating where the thumb lands), a right stick that aims in eight directions and fires while held, plus buttons for the previous/next weapon, the bunny radar and pause.

Players can change the layout under Settings → Touch Controls: show the overlay on touch or only in menus, fixed or floating move stick, opacity, and size. The controls stay clear of display cutouts and rounded corners using SDL's window safe area. Apple TV has no touchscreen, so tvOS never shows the overlay.

## CI release signing secrets

> [!IMPORTANT]
> If a `.github/pending-workflows/` folder exists, the CI and release workflows described here are staged in it, waiting for an account allowed to change workflows to install them. Until a maintainer moves them into `.github/workflows/` (its README has the commands), pushing a tag starts no release and the pull-request CI described in this file doesn't run.

`.github/workflows/ReleaseBuilds.yml` starts production builds when a `vMAJOR.MINOR.PATCH` tag is pushed and requires the Android keystore secrets. The tag must match `version.properties`, and the newest release in `packaging/io.jor.mightymike.appdata.xml` must be that version. Every build must succeed before a complete, checksummed artifact bundle is uploaded to a draft GitHub Release on this repository; publication happens only after downloading and verifying every draft asset. Failed builds or uploads leave no public incomplete release. Re-run the failed workflow to retry; already public releases are never overwritten. For macOS, it uses Developer-ID signing + notarization when all six Apple secrets are configured, and falls back to an ad-hoc-signed, un-notarized `-unsigned.dmg` disk image when none are set (the release notes disclose its ad-hoc signing and lack of notarization); a partial Apple secret set fails the release instead of silently downgrading. Manual workflow runs are smoke builds and label credential-dependent outputs as **unsigned**; they are never attached to a release. The iOS and tvOS jobs intentionally emit unsigned sideload artifacts that must be re-signed before installation on hardware.

To cut a release:

1. Make sure the workflows are installed in `.github/workflows/` (see the note above).
1. Set `GAME_VERSION` (and bump `ANDROID_VERSION_CODE` and `APPLE_BUILD_NUMBER`) in `version.properties`, add the release to `CHANGELOG.md` and `packaging/io.jor.mightymike.appdata.xml`, and set `pkgver` in `packaging/PKGBUILD`.
1. Merge to `master`, then push a matching tag, e.g. `git tag v3.1.0 && git push origin v3.1.0`.

| Secret | Used for |
|--------|----------|
| `APPLE_CODE_SIGN_IDENTITY` | macOS `.app` codesigning identity |
| `APPLE_DEVELOPER_CERTIFICATE_P12_BASE64` / `…_PASSWORD` | macOS signing certificate (base64 `.p12` + password) |
| `APPLE_NOTARIZATION_USERNAME` / `…_PASSWORD` | macOS notarization (notarytool) |
| `APPLE_DEVELOPMENT_TEAM` | macOS notarization team ID |
| `ANDROID_SIGNING_KEY` | base64 Android release keystore |
| `ANDROID_KEY_ALIAS` / `ANDROID_KEYSTORE_PASSWORD` / `ANDROID_KEY_PASSWORD` | Android keystore alias + passwords |

## Licensing packaged builds

Distributions must include both [LICENSE.md](LICENSE.md) and [THIRD-PARTY-LICENSES.md](THIRD-PARTY-LICENSES.md). The latter contains the notices for the pinned SDL3 and Pomme sources and for bundled support data. A system-provided SDL package remains subject to that package’s own license-distribution rules.

## Tests

`ctest --test-dir build` runs the unit and packaging tests: the touch-control logic and layouts, the touch icon atlas, Android asset extraction and build wrappers, the release publisher, and version metadata consistency. The workflow checks read the release workflow from `.github/pending-workflows/` while it is staged there, and from `.github/workflows/` once it is installed.

On Linux, `python3 Tests/StartupSmokeTests.py <path-to-MightyMike>` boots the real game with SDL's offscreen video and dummy audio backends, with and without the touch overlay, and checks that malformed smoke-test flags are refused. It uses two developer options:

- `--smoke-test-frames N` (1–36000) quits cleanly after N presented frames and prints a `SMOKE:` completion line.
- `--smoke-touch-overlay` (requires `--smoke-test-frames`) shows the touch overlay from the start.

CI runs the smoke test against an ASan/UBSan build, the release build, and an SDL_Renderer build. Leak detection remains enabled in the unit suite, but is disabled for the rendering smoke because Mesa/EGL retains process-lifetime driver allocations after unload.
