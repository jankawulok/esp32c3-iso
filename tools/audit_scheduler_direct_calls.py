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
BARE_TARGET = re.compile(r"(?:^|,)\s*([0-9a-f]{8})\s*$")


def audit_image(code, index, targets):
    transfers = []
    for i, (pc, operation, operand) in enumerate(code):
        if operation not in BRANCHES:
            continue
        target = TARGET.search(operand) or BARE_TARGET.search(operand)
        if not target and i >= 2 and operation == "jalr":
            # Recognize the adjacent lui/addi/jalr sequence emitted for the
            # pinned push veneer. Require the same register throughout.
            reg_call = re.fullmatch(r"(?:ra,\s*)?0?\(([a-z][a-z0-9]*)\)", operand)
            if not reg_call:
                reg_call = re.fullmatch(r"([a-z][a-z0-9]*)", operand)
            _, add_op, add_operand = code[i - 1]
            _, load_op, load_operand = code[i - 2]
            if reg_call and add_op == "addi" and load_op == "lui":
                reg = re.escape(reg_call[1])
                if (re.match(rf"^{reg},\s*{reg},", add_operand) and
                        re.match(rf"^{reg},", load_operand)):
                    target = TARGET.search(add_operand)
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


def audit_rom_frame_cbk_dispatch(disassembly):
    """Recover the pinned ROM callback's indirect IP+0x35c (+860 decimal) dispatch.

    In GNU RISC-V objdump, `lw t1,860(a5)` uses decimal +860 = 0x35c
    (r_lld_con_frm_isr = 0x400010d0), NOT hex 0x860 (r_sch_arb_insert_hook).
    This check verifies instructions and register flow in the pinned ROM ELF.
    """
    body = []
    in_body = False
    for line in disassembly.splitlines():
        if re.search(r"<r_lld_con_frm_cbk>:\s*$", line):
            in_body = True
            continue
        if in_body and re.match(r"^[0-9a-f]+\s+<[^>]+>:\s*$", line):
            break
        if not in_body:
            continue
        match = re.match(r"^\s*([0-9a-f]+):\s+(?:[0-9a-f]+\s+)+([a-z][\w.]*)\s*(.*?)\s*$", line)
        if match:
            body.append({"address": int(match[1], 16), "op": match[2], "args": match[3]})
    if not body:
        raise RuntimeError("pinned ROM disassembly lacks r_lld_con_frm_cbk")

    by_address = {insn["address"]: n for n, insn in enumerate(body)}

    def follow(start):
        """Follow one unconditional local jump while locating its indirect jr."""
        visited = []
        index = start
        for _ in range(12):
            if index >= len(body):
                break
            insn = body[index]
            visited.append(insn)
            if insn["op"] in ("jr", "jalr") and insn["args"] == "t1":
                return insn, visited
            if insn["op"] in ("j", "tail"):
                target = re.match(r"([0-9a-f]+)", insn["args"])
                if not target or int(target[1], 16) not in by_address:
                    break
                index = by_address[int(target[1], 16)]
            else:
                index += 1
        return None, visited

    sites = []
    for i, insn in enumerate(body):
        if insn["op"] != "lw" or not re.fullmatch(r"t1\s*,\s*860\(a5\)", insn["args"]):
            continue
        call, path = follow(i + 1)
        status = None
        if call:
            for prior in reversed(path):
                m = re.fullmatch(r"a2\s*,\s*([01])", prior["args"]) if prior["op"] == "li" else None
                if m:
                    status = int(m[1])
                    break
        if call is None or status is None:
            raise RuntimeError(f"unclassified IP+0x35c (+860 decimal) dispatch at {insn['address']:#x}")
        sites.append({"load": hex(insn["address"]), "call": hex(call["address"]),
                      "status_a2": status, "offset": "0x35c (+860 decimal)",
                      "target_symbol": "r_lld_con_frm_isr", "target_address": "0x400010d0",
                      "target_register": "t1"})
    if sorted(site["status_a2"] for site in sites) != [0, 1]:
        raise RuntimeError(f"expected frame callback statuses 0 and 1, got {sites}")
    return {
        "caller": "r_lld_con_frm_cbk",
        "evidence": sites,
        "finding": "ROM LLD indirectly loads IP+0x35c (lw t1,860(a5) = r_lld_con_frm_isr) for callback status 0 and 1, not IP+0x860",
        "scope": "pinned ROM disassembly only; no runtime frequency or global caller completeness claim",
    }


def scan_ip_0x860_loads(disassembly):
    """Scan full disassembly for r_ip_funcs_p loads at +0x860/+0x864 (4096-1952/-1948 or +2144/+2148)."""
    lines = disassembly.splitlines()
    fn = "?"
    matches = []
    for i, line in enumerate(lines):
        m = re.match(r"^[0-9a-f]+\s+<([^>]+)>:\s*$", line)
        if m:
            fn = m.group(1)
        if "<r_ip_funcs_p>" not in line:
            continue
        for wline in lines[i:i + 12]:
            if re.search(r"(-1952|-1948|\b2144\(|\b2148\()", wline):
                pc_match = re.match(r"^\s*([0-9a-f]+):", wline)
                matches.append({
                    "function": fn,
                    "load_ip_pc": line.strip(),
                    "offset_pc": hex(int(pc_match[1], 16)) if pc_match else None,
                    "instruction": wline.strip(),
                })
                break
    return matches


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--elf", required=True, type=Path)
    parser.add_argument("--rom-elf", required=True, type=Path)
    parser.add_argument("--objdump", required=True)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--require-no-app-transfers", action="store_true",
                        help="Fail if the application contains any listed direct scheduler transfer")
    parser.add_argument("--allow-rom-publisher", action="store_true",
                        help="Allow the pinned r_sch_prog_push veneer for queue publication")
    args = parser.parse_args()

    def dump(flag, path):
        return subprocess.check_output([args.objdump, *flag, str(path)], text=True)

    paths = {"app": args.elf, "rom": args.rom_elf}
    hashes = {name: hashlib.sha256(path.read_bytes()).hexdigest() for name, path in paths.items()}
    if hashes["rom"] != "19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c":
        parser.error("ROM ELF does not match the pinned ESP32-C3 rev3 artifact")
    tables = {name: dump(["-t"], path) for name, path in paths.items()}
    full_disassembly = {name: dump(["-d"], path) for name, path in paths.items()}
    code = {name: instructions(full_disassembly[name]) for name in paths}
    targets = {}
    for table in tables.values():
        for line in table.splitlines():
            parts = line.split()
            if len(parts) < 4 or not ROUTE.fullmatch(parts[-1]) or "*UND*" in parts:
                continue
            address = int(parts[0], 16)
            if address:
                targets.setdefault(address, set()).add(parts[-1])

    # The pinned ROM ELF can omit a callable symbol at the zero-filled hook.
    # Match its address independently of the ELF symbol inventory.
    targets.setdefault(0x40001CE0, set()).add("r_sch_arb_insert_hook")

    indexes = {"app": Index(symbols(tables["app"])),
               "rom": Index(rom_code_symbols(tables["rom"], code["rom"]))}
    transfers = {name: audit_image(code[name], indexes[name], targets) for name in paths}
    for name, path in paths.items():
        if hashlib.sha256(path.read_bytes()).hexdigest() != hashes[name]:
            raise RuntimeError(f"{name} changed during audit")
    allowed_publication = [
        row for row in transfers["app"]
        if args.allow_rom_publisher and row["destination"] == "0x40001540"
        and row["scheduler_symbols"] == ["r_sch_prog_push"]
    ]
    unapproved = [row for row in transfers["app"] if row not in allowed_publication]
    report = {
        "sha256": hashes,
        "transfers": transfers,
        "allowed_publication": allowed_publication,
        "unapproved_app_transfers": unapproved,
        "rom_frame_cbk_dispatch": audit_rom_frame_cbk_dispatch(
            dump(["-d", "--disassemble=r_lld_con_frm_cbk"], args.rom_elf)),
        "rom_ip_0x860_loads": scan_ip_0x860_loads(full_disassembly["rom"]),
        "app_ip_0x860_loads": scan_ip_0x860_loads(full_disassembly["app"]),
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
    if args.require_no_app_transfers and unapproved:
        raise SystemExit("FAIL: application still contains unapproved stock scheduler transfers")


if __name__ == "__main__":
    main()
