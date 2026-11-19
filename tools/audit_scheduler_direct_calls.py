#!/usr/bin/env python3
"""Inventory statically resolved transfers into pinned scheduler routes."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

from check_scheduler_rt_closure import Index, instructions, rom_code_symbols, symbols

ROUTE = re.compile(r"r_sch_(?:arb|alarm|plan|slice|prog)_\w+")
BRANCHES = {
    "j", "jal", "jr", "jalr", "call", "tail", "beq", "bne", "beqz", "bnez",
    "bgez", "bltz", "bgeu", "bltu", "bge", "blt", "blez", "bgtz",
}
TARGET = re.compile(r"\b([0-9a-f]+)\s*<([^>]+)>")


def audit_image(code, index, targets):
    transfers = []
    for pc, operation, operand in code:
        if operation not in BRANCHES:
            continue
        target = TARGET.search(operand)
        if not target:
            continue
        address = int(target[1], 16)
        names = targets.get(address)
        if not names:
            continue
        caller = index.containing(pc)
        if caller and caller["address"] <= address < caller["address"] + caller["size"]:
            continue
        transfers.append({
            "pc": hex(pc), "operation": operation,
            "caller": caller["name"] if caller else None,
            "destination": hex(address), "scheduler_symbols": sorted(names),
        })
    return transfers


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--elf", required=True, type=Path)
    parser.add_argument("--rom-elf", required=True, type=Path)
    parser.add_argument("--objdump", required=True)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    def dump(flag, path):
        return subprocess.check_output([args.objdump, flag, str(path)], text=True)

    paths = {"app": args.elf, "rom": args.rom_elf}
    hashes = {name: hashlib.sha256(path.read_bytes()).hexdigest() for name, path in paths.items()}
    if hashes["rom"] != "19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c":
        parser.error("ROM ELF does not match the pinned ESP32-C3 rev3 artifact")
    tables = {name: dump("-t", path) for name, path in paths.items()}
    code = {name: instructions(dump("-d", path)) for name, path in paths.items()}
    targets = {}
    for table in tables.values():
        for line in table.splitlines():
            parts = line.split()
            if len(parts) < 4 or not ROUTE.fullmatch(parts[-1]) or "*UND*" in parts:
                continue
            address = int(parts[0], 16)
            if address:
                targets.setdefault(address, set()).add(parts[-1])

    indexes = {"app": Index(symbols(tables["app"])),
               "rom": Index(rom_code_symbols(tables["rom"], code["rom"]))}
    transfers = {name: audit_image(code[name], indexes[name], targets) for name in paths}
    for name, path in paths.items():
        if hashlib.sha256(path.read_bytes()).hexdigest() != hashes[name]:
            raise RuntimeError(f"{name} changed during audit")
    report = {
        "sha256": hashes,
        "transfers": transfers,
        "limits": [
            "Static transfer references do not establish runtime reachability.",
            "Indirect targets, unnamed body aliases and table selection require separate evidence.",
            "The inventory includes programmer helpers intentionally preserved by the handoff.",
        ],
    }
    with args.output.open("x") as out:
        json.dump(report, out, indent=2)
        out.write("\n")
    print("Direct scheduler transfers", {name: len(rows) for name, rows in transfers.items()})


if __name__ == "__main__":
    main()
