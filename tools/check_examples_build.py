#!/usr/bin/env python3
"""Verify ESP32-C3 target builds across examples without touching Git working tree state."""

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

repo = Path(__file__).resolve().parent.parent

BUILDS = [
    ("auracast_speaker_mono", "examples/auracast_speaker", []),
    ("auracast_speaker_dual", "examples/auracast_speaker", ["-DC3_AURACAST_TWO_BIS=ON"]),
    ("auracast_speaker_sched", "examples/auracast_speaker", ["-DC3_AURACAST_REPLACEMENT_SCHED=ON"]),
    ("auracast_speaker_v3", "examples/auracast_speaker", ["-DC3_AURACAST_SCHED_V3=ON"]),
    ("auracast_speaker_payload", "examples/auracast_speaker", ["-DC3_CIS_RE_NATIVE_PAYLOAD_ONLY=ON"]),
    ("bis_player_v3", "examples/bis_player", ["-DC3_BIS_PLAYER_SCHED_V3=ON"]),
    ("bis_player_continuous", "examples/bis_player", ["-DC3_BIS_PLAYER_CONTINUOUS=ON"]),
    ("iso_receiver_default", "examples/iso_receiver", []),
    ("iso_receiver_bap", "examples/iso_receiver", ["-DC3_ISO_RECEIVER_BAP_STREAMS=ON"]),
]


def main() -> int:
    if "IDF_PATH" not in os.environ:
        print("Error: source ESP-IDF export.sh (IDF_PATH not set)", file=sys.stderr)
        return 1

    idf_py = shutil.which("idf.py")
    if not idf_py:
        print("Error: idf.py not in PATH", file=sys.stderr)
        return 1

    for name, rel_dir, cmake_args in BUILDS:
        proj_dir = repo / rel_dir
        sdkconfig = proj_dir / "sdkconfig"
        lockfile = proj_dir / "dependencies.lock"
        had_sdkconfig = sdkconfig.exists()
        had_lock = lockfile.exists()
        if not had_sdkconfig and sdkconfig.exists():
            sdkconfig.unlink()
        print(f"=== Building {name} ({rel_dir} {' '.join(cmake_args)}) ===", flush=True)
        with tempfile.TemporaryDirectory(prefix=f"c3-build-{name}-") as build_dir:
            try:
                if sdkconfig.exists() and not had_sdkconfig:
                    sdkconfig.unlink()
                cmd = [
                    idf_py,
                    "-C",
                    str(proj_dir),
                    "-B",
                    build_dir,
                    f"-DSDKCONFIG={Path(build_dir) / 'sdkconfig'}",
                    "-DIDF_TARGET=esp32c3",
                    *cmake_args,
                    "build",
                ]
                subprocess.run(cmd, check=True)
            finally:
                if not had_sdkconfig and sdkconfig.exists():
                    sdkconfig.unlink()
                if not had_lock and lockfile.exists():
                    lockfile.unlink()
        print(f"=== {name}: PASS ===", flush=True)

    print("All example ESP32-C3 builds passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
