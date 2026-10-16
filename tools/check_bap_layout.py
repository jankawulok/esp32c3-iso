#!/usr/bin/env python3
"""Compile SDK BAP codec/ISO path layout evidence for C3; never execute it.
Uses the existing firmware manifest, including its toolchain response file.
"""
import argparse
import json
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--build", type=Path, default=ROOT / "examples/bis_player/build")
p.add_argument("--idf", type=Path, required=True)
args = p.parse_args()
try:
    commands = json.loads((args.build / "compile_commands.json").read_text())
    entry = next(c for c in commands if Path(c["file"]).name == "c3_native_receiver_owner.c")
    words = entry.get("arguments") or shlex.split(entry["command"])
    # Preserve SDK libc/target selection from @toolchain/cflags. No original
    # output/dependency arguments are reused; write only to temporary storage.
    flags = [w for w in words if w.startswith(("-I", "-D", "-m", "-std=", "@"))]
    with tempfile.TemporaryDirectory(prefix="c3-bap-layout-") as directory:
        subprocess.run([words[0], *flags,
            "-I" + str(args.idf.resolve() / "components/bt/esp_ble_audio/include"),
            "-c", str(ROOT / "components/c3_cis_re/tests/c3_bap_layout_probe.c"),
            "-o", str(Path(directory) / "layout.o")], cwd=entry["directory"], check=True)
except (OSError, ValueError, StopIteration, subprocess.CalledProcessError) as error:
    p.exit(1, f"BAP layout evidence failed: {error}\n")
print("BAP codec/ISO path C3 layout: PASS (compile only; no archive execution)")
