#!/usr/bin/env python3
"""Audit direct code placement from retained scheduler roots in an actual C3 ELF.
Indirect callbacks, data residency, timing and ROM internals remain explicit unknowns.
"""
import argparse
import bisect
import hashlib
import json
from pathlib import Path
import re
import subprocess

DEFAULT_ROOTS = ["c3_sched_dispatch_run", "c3_sched_dispatch_apply_timers",
                 "c3_sched_engine_admit", "c3_sched_engine_retry",
                 "c3_sched_engine_pop_observed", "c3_sched_engine_skip_observed"]


def symbols(text):
    result = []
    for line in text.splitlines():
        p = line.split()
        if len(p) >= 6 and p[-4] == "F":
            try:
                result.append({"address": int(p[0], 16), "size": int(p[-2], 16),
                               "section": p[-3], "name": p[-1]})
            except ValueError:
                continue
    return result


def instructions(text):
    result = []
    for line in text.splitlines():
        m = re.match(r"^\s*([0-9a-f]+):\s+[0-9a-f]+\s+(\S+)(?:\s+(.*))?$", line)
        if m:
            result.append((int(m[1], 16), m[2], m[3] or ""))
    return sorted(result, key=lambda row: row[0])


def rom_code_symbols(text, code):
    # The pinned ROM ELF exports many SDK thunks as NOTYPE, size0 labels.
    # Require BOTH an executable-text label and an instruction at that address;
    # a bare ABS symbol/address is not sufficient placement evidence.
    result = symbols(text)
    pcs = {row[0] for row in code}
    for line in text.splitlines():
        p = line.split()
        if len(p) < 5 or p[-3] not in (".text", ".fixed.text"):
            continue
        try:
            address, size = int(p[0], 16), int(p[-2], 16)
        except ValueError:
            continue
        if address in pcs:
            result.append({"address": address, "size": size, "section": p[-3], "name": p[-1]})
    return result


class Index:
    def __init__(self, records):
        self.by_address = {}
        self.by_name = {}
        for record in records:
            self.by_name[record["name"]] = record
            # Keep widest alias at an address, preferring named scheduler exports.
            old = self.by_address.get(record["address"])
            if old is None or (record["size"], record["name"].startswith("c3_")) > (
                    old["size"], old["name"].startswith("c3_")):
                self.by_address[record["address"]] = record
        self.starts = sorted(self.by_address)

    def containing(self, address):
        at = bisect.bisect_right(self.starts, address) - 1
        if at < 0:
            return None
        record = self.by_address[self.starts[at]]
        return record if (address == record["address"] or
                          address < record["address"] + record["size"]) else None


def audit(elf_symbols, rom_symbols, code, roots):
    index, rom = Index(elf_symbols), Index(rom_symbols)
    queue, visited, failures, indirect, rom_calls = [], {}, [], [], {}
    for root in roots:
        record = index.by_name.get(root)
        if record is None:
            failures.append({"root": root, "reason": "root absent; force-link it before auditing"})
        else:
            queue.append(record)
    code_addresses = [row[0] for row in code]
    while queue:
        record = queue.pop()
        address = record["address"]
        if address in visited:
            continue
        visited[address] = record
        if not record["section"].startswith(".iram"):
            failures.append({"function": record["name"], "address": hex(address),
                             "reason": "reachable ELF code outside IRAM", "section": record["section"]})
        if re.search(r"(^|_)(malloc|calloc|realloc|free|esp_log|vTaskDelay)(_|$)", record["name"]):
            failures.append({"function": record["name"], "reason": "heap/logging/blocking dependency"})
        first = bisect.bisect_left(code_addresses, address)
        last = bisect.bisect_left(code_addresses, address + record["size"])
        if not record["size"] or first == last or code[first][0] != address:
            failures.append({"function": record["name"], "reason": "missing/empty disassembled function body"})
        for pc, mnemonic, operands in code[first:last]:
            if mnemonic not in ("jal", "jalr", "j", "jr", "call", "tail", "beq", "bne",
                                "beqz", "bnez", "bgez", "bltz", "bgeu", "bltu", "bge",
                                "blt", "blez", "bgtz"):
                continue
            if mnemonic == "jr" and operands.strip() == "ra":
                continue
            target = re.search(r"\b([0-9a-f]+)\s*<", operands)
            if target is None:
                if mnemonic in ("jalr", "jr"):
                    indirect.append({"function": record["name"], "pc": hex(pc), "operand": operands})
                else:
                    failures.append({"function": record["name"], "pc": hex(pc),
                                     "reason": "unparsed direct transfer", "operand": operands})
                continue
            destination = int(target[1], 16)
            if address <= destination < address + record["size"]:
                continue
            callee = index.containing(destination)
            if callee is not None and callee["section"] != "*ABS*":
                queue.append(callee)
                continue
            # App ELF can expose ROM functions as ABS aliases with no body.
            # Accept only after resolving in the independently pinned ROM ELF.
            callee = rom.containing(destination)
            if callee is not None:
                rom_calls[destination] = {"address": hex(destination), "name": callee["name"]}
            else:
                failures.append({"function": record["name"], "pc": hex(pc),
                                 "reason": "target absent from ELF and supplied ROM code symbols",
                                 "target": hex(destination)})
    return {"roots": roots, "direct_code_placement_pass": not failures,
            "fully_closed": not failures and not indirect,
            "elf_functions_reached": len(visited),
            "elf_function_bytes": sum(row["size"] for row in visited.values()),
            "rom_targets": list(rom_calls.values()), "indirect_calls": indirect, "failures": failures,
            "limitations": ["Indirect callbacks/services not resolved", "Data residency not audited",
                            "ROM internals not traversed", "No IRQ/context/stack/timing or hardware qualification"]}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--elf", type=Path, required=True)
    p.add_argument("--rom-elf", type=Path, required=True)
    p.add_argument("--objdump", required=True)
    p.add_argument("--root", action="append")
    args = p.parse_args()
    rom_hash = hashlib.sha256(args.rom_elf.read_bytes()).hexdigest()
    if rom_hash != "19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c":
        p.error("ROM ELF does not match the pinned ESP32-C3 rev3 artifact")
    def read(path, option):
        return subprocess.check_output([args.objdump, option, str(path)], text=True)
    result = audit(symbols(read(args.elf, "-t")),
                   rom_code_symbols(read(args.rom_elf, "-t"), instructions(read(args.rom_elf, "-d"))),
                   instructions(read(args.elf, "-d")), args.root or DEFAULT_ROOTS)
    result["elf_sha256"] = hashlib.sha256(args.elf.read_bytes()).hexdigest()
    result["rom_sha256"] = rom_hash
    result["elf"] = str(args.elf)
    result["rom_elf"] = str(args.rom_elf)
    print(json.dumps(result, indent=2))
    return 0 if result["direct_code_placement_pass"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
