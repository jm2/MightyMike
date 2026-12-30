# Mighty Mike changelog

- **3.1.0 (NOT RELEASED YET)**

    - New ports: Android (phones, tablets and Android TV), iOS/iPadOS, and tvOS.
    - On-screen touch controls for phones, tablets and touchscreen computers.
      They appear on the first touch and hide as soon as a keyboard, mouse or
      gamepad is used. In-game: a left stick to walk, a right stick to aim and
      fire, and buttons for weapons, the bunny radar and pause. In menus: a D-pad
      with OK/Back. Size, opacity and fixed/floating move stick are adjustable
      under Settings → Touch Controls.
    - Mobile: the game pauses and saves settings when sent to the background, and
      the Android back button goes back in menus and pauses during play.
    - Apple TV: saves, high scores and settings are mirrored into persistent
      storage so tvOS can't purge them.
    - Updated to SDL 3, built from a pinned source checkout on every platform.
    - New Linux packages: deb, rpm, Arch and Flatpak (x86_64 and aarch64), plus a
      Windows ARM64 build.
    - Release builds are published straight from this repository's GitHub Actions
      when a version tag is pushed.
    - **NOTE:** The Mac version now requires macOS 10.13.

- **3.0.2 hotfix for Windows only (Feb. 5, 2023)**

    - Fix Windows version stuck on black screen if CPU has 32 threads or more.
      Mac and Linux versions aren't affected, so the hotfix was only issued for Windows. (#13)

- **3.0.2 (Jan. 28, 2023)**

    - Custom OpenGL-based framebuffer renderer. Better performance/power efficiency
      than the previous renderer.

    - macOS: Don't quit on ⌘W; prevent accidental quitting on ⌘Q

    - Updated to SDL 2.26.2

    - Stability fixes

    - New build targets: Linux aarch64 (ARM64) and Mac OS X Tiger (PowerPC)

- **3.0.1 (Apr. 26, 2022)**

    - Color correction setting which remaps display colors from Apple RGB profile
      (i.e. what the game was developed for) to sRGB (i.e. what it's more likely to be running on).
      (Contributed by @elasota, thanks!)

    - Fixed rare crash when enemy gets close to playfield boundaries (#10).

    - Fixed incorrect weapon firing rate in fixed-framerate mode.

    - Fixed window going black when smaller than 640x480 with pixel-perfect upscaling.

    - Added maximum windowed zoom setting (#2).

    - macOS build is now notarized (#8).

    - Updated to SDL 2.0.22, which fixes issues with some controllers on macOS.

- **3.0.0 (Apr. 12, 2021)**

    - Major update so the game works on modern systems. 

    - Presentation enhancements (widescreen mode, twin stick controls, dithering filter, etc.)

---

- **2.x (2000)** Re-released as Mighty Mike
  
---

- **1.x (1995)** Initial release under the name "Power Pete"
