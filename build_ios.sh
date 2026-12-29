#!/bin/bash
set -e

# iOS Build Script for Mighty Mike
# Usage: ./build_ios.sh [device|simulator]
#
# Env knobs (sensible defaults for local dev; the CI release job sets these):
#   CODE_SIGNING_ALLOWED   set to NO for an unsigned build   (default: YES)
#   PACKAGE                set to 1 to emit a sideloadable    (default: 0)
#                          unsigned .ipa (device target only)
#   IOS_DEPLOYMENT_TARGET  override minimum iOS version       (default: 13.0)
#   IOS_SIM_ARCHS          override simulator architectures   (default: host arch)

IOS_DEPLOYMENT_TARGET="${IOS_DEPLOYMENT_TARGET:-13.0}"

if [ "$#" -gt 1 ]; then
    echo "Usage: $0 [device|simulator]" >&2
    exit 2
fi
TARGET=${1-simulator}
case "$TARGET" in
    device|simulator) ;;
    *) echo "Usage: $0 [device|simulator]" >&2; exit 2 ;;
esac

echo "=== Building Mighty Mike for iOS ($TARGET) ==="

# Configuration
if [ "$TARGET" == "device" ]; then
    BUILD_DIR="build-ios-device"
    SDK="iphoneos"
    ARCHS="arm64"
    OUT_SUBDIR="Release-iphoneos"
else
    BUILD_DIR="build-ios-simulator"
    SDK="iphonesimulator"
    # Default to the host architecture for faster local/CI simulator builds;
    # set IOS_SIM_ARCHS="x86_64;arm64" to build a universal simulator bundle.
    ARCHS="${IOS_SIM_ARCHS:-$(uname -m)}"
    OUT_SUBDIR="Release-iphonesimulator"
fi

# Step 0: Use the same SDL source submodule as every other platform.
if [ ! -f "extern/SDL3/CMakeLists.txt" ]; then
    echo "Error: SDL3 submodule is missing."
    echo "Run: git submodule update --init --recursive"
    exit 1
fi

# Step 1: Configure with CMake
echo "=== Configuring CMake for iOS ($SDK, deployment target $IOS_DEPLOYMENT_TARGET) ==="
cmake -G Xcode \
    -S . \
    -B "$BUILD_DIR" \
    -DCMAKE_SYSTEM_NAME=iOS \
    -DCMAKE_OSX_SYSROOT="$SDK" \
    -DCMAKE_OSX_ARCHITECTURES="$ARCHS" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$IOS_DEPLOYMENT_TARGET" \
    -DBUILD_SDL_FROM_SOURCE=ON \
    -DSDL_STATIC=ON \
    -DSDL_SHARED=OFF \
    -DBUILD_TESTING=OFF \
    -DCMAKE_BUILD_TYPE=Release

# Step 2: Build. CI sets CODE_SIGNING_ALLOWED=NO so a hosted runner with no Apple certs
# can still produce an (unsigned) device build.
echo "=== Building with Xcode ==="
BUILD_EXTRA=()
if [ "${CODE_SIGNING_ALLOWED:-YES}" == "NO" ]; then
    BUILD_EXTRA=(-- CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO CODE_SIGN_IDENTITY="" CODE_SIGN_ENTITLEMENTS="")
fi
cmake --build "$BUILD_DIR" --config Release "${BUILD_EXTRA[@]}"

echo "=== Build complete! ==="
APP_BUNDLE="$BUILD_DIR/$OUT_SUBDIR/MightyMike.app"

# Verify the bundle: SDL_Renderer draws with Metal (no OpenGL ES), and the game data ships inside.
OTOOL_DEPS="$(otool -L "$APP_BUNDLE/MightyMike")"
if ! printf '%s\n' "$OTOOL_DEPS" | grep -q 'Metal.framework'; then
    echo "Error: MightyMike binary is not linked against Metal.framework" >&2
    printf '%s\n' "$OTOOL_DEPS" >&2
    exit 1
fi
if printf '%s\n' "$OTOOL_DEPS" | grep -q 'OpenGLES.framework'; then
    echo "Error: MightyMike binary unexpectedly links Apple's deprecated OpenGLES.framework!" >&2
    printf '%s\n' "$OTOOL_DEPS" >&2
    exit 1
fi
for required in Data/System/Application.rsrc Data/System/gamecontrollerdb.txt Data/Images/touchcontrols.png; do
    if [ ! -s "$APP_BUNDLE/$required" ]; then
        echo "Error: Missing $required in $APP_BUNDLE" >&2
        exit 1
    fi
done
if [ -e "$APP_BUNDLE/MightyMike.icns" ]; then
    echo "Error: Desktop macOS MightyMike.icns should not be bundled in iOS app!" >&2
    exit 1
fi
DSYM_BUNDLE="$BUILD_DIR/$OUT_SUBDIR/MightyMike.app.dSYM"
if [ ! -s "$DSYM_BUNDLE/Contents/Resources/DWARF/MightyMike" ]; then
    echo "Error: Expected non-empty dSYM bundle at $DSYM_BUNDLE" >&2
    exit 1
fi
echo "Verified iOS bundle (Metal renderer, OpenGLES.framework absent, game data present, dSYM generated)."

# Step 3 (optional): wrap the .app in the conventional Payload/ layout as an UNSIGNED .ipa
# for sideload/re-sign tools (AltStore / Sideloadly), and archive the sibling .dSYM for
# crash symbolication. Device target only.
if [ "${PACKAGE:-0}" == "1" ] && [ "$TARGET" == "device" ]; then
    GAME_VERSION=$(sed -n 's/^GAME_VERSION=//p' version.properties)
    if [ -z "$GAME_VERSION" ]; then
        echo "Error: GAME_VERSION is missing from version.properties"
        exit 1
    fi
    IPA="MightyMike-${GAME_VERSION}-ios-unsigned.ipa"
    DSYM_ZIP_ABS="$PWD/MightyMike-${GAME_VERSION}-ios-dSYM.zip"
    echo "=== Packaging $IPA (UNSIGNED; re-sign with AltStore/Sideloadly to install) ==="
    rm -rf Payload "$IPA" "$DSYM_ZIP_ABS"
    mkdir -p Payload
    cp -R "$APP_BUNDLE" Payload/
    zip -qry "$IPA" Payload
    rm -rf Payload
    ( cd "$BUILD_DIR/$OUT_SUBDIR" && zip -qry "$DSYM_ZIP_ABS" MightyMike.app.dSYM )
    echo "Unsigned IPA: $IPA"
    echo "iOS dSYM archive: $(basename "$DSYM_ZIP_ABS")"
elif [ "$TARGET" == "simulator" ]; then
    echo "App bundle: $APP_BUNDLE"
    echo ""
    echo "To run in simulator:"
    echo "  xcrun simctl boot 'iPhone 15 Pro'"
    echo "  xcrun simctl install booted $APP_BUNDLE"
    echo "  xcrun simctl launch booted io.jor.mightymike"
else
    echo "App bundle: $APP_BUNDLE"
    echo ""
    echo "To install on device, open in Xcode:"
    echo "  open $BUILD_DIR/MightyMike.xcodeproj"
fi
