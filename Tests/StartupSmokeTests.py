#!/usr/bin/env python3
"""Boot the real game headlessly: data loading, rendering, the touch overlay, and teardown.

Usage: StartupSmokeTests.py <path to MightyMike executable>

Runs with SDL's offscreen video driver and dummy audio, so no display is needed.
"""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


def run(binary: Path, args: list[str], marker: str | None = None, rejection: str | None = None) -> str:
    with tempfile.TemporaryDirectory(prefix="mm-smoke-", dir=os.environ.get("TMPDIR") or "/var/tmp") as scratch:
        env = os.environ.copy()
        env.update(
            HOME=scratch,
            XDG_CONFIG_HOME=scratch,
            XDG_CACHE_HOME=scratch,
            XDG_DATA_HOME=scratch,
            SDL_VIDEO_DRIVER="offscreen",
            SDL_AUDIO_DRIVER="dummy",
            LIBGL_ALWAYS_SOFTWARE="1",
            UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1",
            # Mesa/EGL keeps process-lifetime allocations after SDL unloads the driver.
            # ASan/UBSan errors stay fatal; leak detection remains on in the unit tests.
            ASAN_OPTIONS="halt_on_error=1:detect_leaks=0",
        )
        result = subprocess.run([str(binary), *args], env=env, cwd=scratch,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, timeout=120)
    output = result.stdout
    if rejection is not None:
        passed = result.returncode != 0 and rejection in output
    else:
        passed = result.returncode == 0 and marker in output
    if (not passed or "ERROR: AddressSanitizer" in output or "runtime error:" in output
            or "Touch controls disabled" in output or "Couldn't decode touch overlay atlas" in output):
        raise AssertionError(f"Smoke run failed for {args} (exit {result.returncode}):\n{output}")
    print(f"PASS: {' '.join(args)}", flush=True)
    return output


def main() -> None:
    binary = Path(sys.argv[1]).resolve(strict=True)

    # Boot to the title sequence and quit cleanly
    run(binary, ["--smoke-test-frames", "90"], marker="SMOKE: presented 90 frames (touch overlay hidden)")

    # Same, with the touch overlay shown: decodes the atlas and draws it every frame
    run(binary, ["--smoke-test-frames", "90", "--smoke-touch-overlay"],
        marker="SMOKE: presented 90 frames (touch overlay visible)")

    # Malformed flags are refused before anything starts
    for args, message in (
        (["--smoke-test-frames"], "--smoke-test-frames requires a value"),
        (["--smoke-test-frames", "0"], "Invalid --smoke-test-frames value '0'"),
        (["--smoke-test-frames", "36001"], "Invalid --smoke-test-frames value '36001'"),
        (["--smoke-test-frames", "12frames"], "Invalid --smoke-test-frames value '12frames'"),
        (["--smoke-touch-overlay"], "--smoke-touch-overlay requires --smoke-test-frames"),
    ):
        run(binary, args, rejection=message)


if __name__ == "__main__":
    main()
