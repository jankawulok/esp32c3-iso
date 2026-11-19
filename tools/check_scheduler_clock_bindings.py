#!/usr/bin/env python3
"""Extract a same-image C3 clock/OSI expectation manifest. No live reads or binding."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess


def named(text, name):
    matches = []
    for line in text.splitlines():
        p = line.split()
        if len(p) >= 5 and p[-1] == name:
            try:
                matches.append({"address": int(p[0], 16), "size": int(p[-2], 16), "section": p[-3]})
            except ValueError:
                pass
    if len(matches) != 1:
        raise ValueError("missing/ambiguous ELF symbol: " + name)
    return matches[0]


def section_bytes(text):
    data = {}
    for line in text.splitlines():
        match = re.match(r"^\s*([0-9a-fA-F]+)\s+(.*)$", line)
        if not match:
            continue
        at = int(match[1], 16)
        # GNU objdump separates hex words with single spaces and the ASCII
        # column with padding. Never parse ASCII that happens to look like hex.
        words = match[2].split("  ", 1)[0].split()
        for word in words[:4]:
            if not re.fullmatch(r"[0-9a-fA-F]{8}", word):
                break
            for byte in bytes.fromhex(word):
                data[at] = byte
                at += 1
    return data


def manifest(symbol_table, memory):
    source = named(symbol_table, "osi_funcs_ro")
    getter = named(symbol_table, "r_rwip_time_get")
    disable = named(symbol_table, "global_interrupt_disable")
    restore = named(symbol_table, "global_interrupt_restore")
    if source["size"] < 28:
        raise ValueError("OSI source is smaller than recovered prefix")
    try:
        prefix = bytes(memory[source["address"] + i] for i in range(28))
    except KeyError as error:
        raise ValueError("incomplete OSI prefix bytes") from error
    magic, version = struct.unpack_from("<II", prefix)
    if (magic, version) != (0xFADEBEAD, 0x1000B):
        raise ValueError("OSI magic/version differs from pinned C3 source")
    if struct.unpack_from("<II", prefix, 20) != (disable["address"], restore["address"]):
        raise ValueError("OSI critical slots do not point at named SDK wrappers")
    if any(not item["section"].startswith(".iram") for item in (disable, restore)):
        raise ValueError("SDK critical wrapper is outside IRAM")
    routes = {"getter": getter["address"], "disable": disable["address"], "restore": restore["address"]}
    if getter["address"] != 0x400014B4 or any(not value or value & 1 for value in routes.values()):
        raise ValueError("getter thunk/target alignment differs from pinned C3 ABI")
    return {"expected_routes": routes, "osi_source": source,
            "limitations": ["Same-image expectation data only", "No live table/lifetime/awake proof",
                            "No IRQ/sleep/latency qualification", "No native execution or route installation"]}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--elf", type=Path, required=True)
    p.add_argument("--objdump", required=True)
    args = p.parse_args()
    symbols = subprocess.check_output([args.objdump, "-t", str(args.elf)], text=True)
    source = named(symbols, "osi_funcs_ro")
    dump = subprocess.check_output([args.objdump, "-s", "--start-address=" + hex(source["address"]),
                                    "--stop-address=" + hex(source["address"] + 28), str(args.elf)], text=True)
    result = manifest(symbols, section_bytes(dump))
    result["elf_sha256"] = hashlib.sha256(args.elf.read_bytes()).hexdigest()
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
