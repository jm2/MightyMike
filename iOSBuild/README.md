# Building Mighty Mike for iOS and tvOS

## Prerequisites

- **macOS** with **Xcode 15+** (iOS and tvOS SDKs)
- **CMake 3.21+** (`brew install cmake`)
- The source submodules: `git submodule update --init --recursive`

Run every command below from the repository root (the directory containing
`build_ios.sh` and `CMakeLists.txt`), not from `iOSBuild/`.

## Quick Build (Simulator)

```bash
./build_ios.sh simulator
./build_tvos.sh simulator
```

## Quick Build (Device)

```bash
./build_ios.sh device
./build_tvos.sh device
```

> **Note:** Installing a directly signed device build requires an Apple Developer account
> and valid provisioning profile.

To produce an unsigned device package for later re-signing with Xcode, AltStore, or
Sideloadly, no developer certificate is required:

```bash
CODE_SIGNING_ALLOWED=NO PACKAGE=1 ./build_ios.sh device
CODE_SIGNING_ALLOWED=NO PACKAGE=1 ./build_tvos.sh device
```

These emit clearly labeled `*-ios-unsigned.ipa` and `*-tvos-unsigned.zip` packages (plus
matching `*-dSYM.zip` archives for crash symbolication); they are not directly installable
until they have been signed for the destination device.

## Manual Build Steps

### 1. Configure CMake

```bash
# For iOS Simulator
cmake -G Xcode -S . -B build-ios-simulator \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_SYSROOT=iphonesimulator \
    -DCMAKE_OSX_ARCHITECTURES="x86_64;arm64" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
    -DBUILD_SDL_FROM_SOURCE=ON \
    -DSDL_STATIC=ON \
    -DSDL_SHARED=OFF

# For iOS Device
cmake -G Xcode -S . -B build-ios-device \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_SYSROOT=iphoneos \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
    -DBUILD_SDL_FROM_SOURCE=ON \
    -DSDL_STATIC=ON \
    -DSDL_SHARED=OFF
```

For tvOS, use `-DCMAKE_SYSTEM_NAME=tvOS` with `-DCMAKE_OSX_SYSROOT=appletvsimulator` or
`appletvos`.

### 2. Build with Xcode

```bash
cmake --build build-ios-simulator --config Release
```

Or open in Xcode:
```bash
open build-ios-simulator/MightyMike.xcodeproj
```

### 3. Run in Simulator

```bash
xcrun simctl boot 'iPhone 15 Pro'
xcrun simctl install booted build-ios-simulator/Release-iphonesimulator/MightyMike.app
xcrun simctl launch booted io.jor.mightymike
```

## Icons and Top Shelf Images

The icons in `iOSBuild/MightyMike/Assets.xcassets` and `tvOSBuild/MightyMike/Assets.xcassets`
(and the Android launcher icons and TV banners) are generated from the game's own artwork by
`tools/make_platform_icons.py` (requires Pillow). Re-run it after changing the source art.

| File | Size | Purpose |
|------|------|---------|
| `AppIcon.appiconset/Icon-1024.png` | 1024×1024 | iOS app icon (Xcode derives the other sizes) |
| `App Icon.imagestack` | 400×240 | tvOS Home Screen icon (layered: curtain back, medallion front) |
| `App Icon - App Store.imagestack` | 1280×768 | tvOS App Store icon (same two layers) |
| `Top Shelf Image.imageset` | 1920×720 | tvOS Top Shelf |
| `Top Shelf Image Wide.imageset` | 2320×720 | tvOS wide Top Shelf |

## Rendering and Input Notes

- iOS and tvOS draw through SDL's renderer on its Metal backend; Apple's deprecated
  `OpenGLES.framework` is not linked. `build_ios.sh` and `build_tvos.sh` check this.
- The game data ships inside the app bundle at `MightyMike.app/Data`. Saves, high scores and
  preferences live in the app's `Library/Preferences/MightyMike` folder.
- On iPhone and iPad the on-screen touch controls appear as soon as the screen is touched, and
  hide again when a keyboard or game controller is used. Their size, opacity and stick placement
  are under Settings → Touch Controls.
- On Apple TV the Siri Remote works as a simple game controller,
  and an MFi or Xbox/PlayStation controller is recommended. tvOS can purge an app's caches at any
  time, so saves and settings are also kept in the app's `NSUserDefaults` and restored on launch.

## Troubleshooting

### "No signing certificate" error
- Open Xcode, go to Signing & Capabilities
- Select your development team
- For testing, enable "Automatically manage signing"

### Build fails on Apple silicon for simulator
- Ensure you're building for both architectures: `x86_64;arm64`, or only the host
  architecture (`IOS_SIM_ARCHS=arm64 ./build_ios.sh simulator`)
