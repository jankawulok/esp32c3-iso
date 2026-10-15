#!/usr/bin/env python3
"""Read-only BAP archive boundary inventory. No firmware patching or execution.
Print JSON evidence; review it against docs/reverse_engineering/bap_sink_integration.md.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

MEMBERS = ("bap_broadcast_sink.c.o", "bap_iso.c.o", "bap_stream.c.o")


def run(command, **kwargs):
    return subprocess.check_output(command, **kwargs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--idf", type=Path, default=os.environ.get("IDF_PATH"))
    parser.add_argument("--tool-prefix", default="riscv32-esp-elf-")
    args = parser.parse_args()
    if args.idf is None:
        parser.error("set IDF_PATH or pass --idf")
    base = args.idf / "components/bt/esp_ble_audio"
    archive = base / "lib/lib/esp32h4/libble_audio.a"
    try:
        output = {
            "sdk_commit": run(["git", "-C", str(args.idf), "rev-parse", "HEAD"], text=True).strip(),
            "archive": str(archive.relative_to(args.idf)),
            "archive_sha256": hashlib.sha256(archive.read_bytes()).hexdigest(),
            "objects": {},
        }
        with tempfile.TemporaryDirectory(prefix="c3-bap-audit-") as temp:
            for member in MEMBERS:
                obj = Path(temp) / member
                obj.write_bytes(run([args.tool_prefix + "ar", "p", str(archive), member]))
                headers = run([args.tool_prefix + "readelf", "-h", "-A", str(obj)], text=True)
                disassembly = run([args.tool_prefix + "objdump", "-dr", str(obj)], text=True)
                section, calls = None, []
                for line in disassembly.splitlines():
                    found = re.match(r"Disassembly of section (.*):", line)
                    if found:
                        section = found[1]
                    found = re.search(r"([0-9a-f]+): R_RISCV_CALL(?:_PLT)?\s+(\S+)", line)
                    if found and found[2].startswith(("bt_iso_", "lib_calloc", "lib_free")):
                        calls.append({"section": section, "offset": "0x" + found[1], "target": found[2]})
                output["objects"][member] = {
                    "sha256": hashlib.sha256(obj.read_bytes()).hexdigest(),
                    "elf_flags": re.search(r"Flags:\s*(.*)", headers)[1],
                    "isa": re.search(r'Tag_RISCV_arch:\s*"([^"]+)"', headers)[1],
                    "direct_calls": calls,
                }
        print(json.dumps(output, indent=2))
    except (OSError, subprocess.CalledProcessError, TypeError) as error:
        parser.exit(1, f"BAP audit failed: {error}\n")


if __name__ == "__main__":
    main()
