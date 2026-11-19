#!/usr/bin/env python3
"""Read-only scheduler symbol/relocation/indirect-call inventory. No ABI inference."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


def inventory(disassembly):
    member = section = ''
    references, indirect = [], []
    for line in disassembly.splitlines():
        m = re.match(r'([^ ]+):\s+file format', line)
        if m:
            member, section = m[1], ''
        m = re.match(r'Disassembly of section ([^:]+):', line)
        if m:
            section = m[1]
        m = re.search(r'\b(R_RISCV_\w+)\s+(\S+)', line)
        if m and 'sch_' in m[2]:
            references.append(dict(member=member, section=section,
                                   relocation=m[1], target=m[2], raw=line.strip()))
        # Local .L labels do not establish a calling function. Preserve section
        # plus instruction site instead of labeling them as function names.
        if re.match(r'\s*[0-9a-f]+:\s+[0-9a-f]+\s+(?:jalr|jr)\b', line):
            indirect.append(dict(member=member, section=section, raw=line.strip()))
    return dict(scheduler_references=references, indirect_sites=indirect,
                limits='Relocations and indirect instructions only. Not complete call graph, ROM coverage or verified hooks.')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--archive', required=True, type=Path)
    p.add_argument('--objdump', required=True, type=Path)
    p.add_argument('--output', required=True, type=Path)
    a = p.parse_args()
    if a.output.exists():
        p.error('output already exists; select a new evidence file')
    before = hashlib.sha256(a.archive.read_bytes()).hexdigest()
    run = subprocess.run([str(a.objdump), '-dr', str(a.archive)],
                         check=True, capture_output=True, text=True)
    after = hashlib.sha256(a.archive.read_bytes()).hexdigest()
    if before != after:
        raise RuntimeError('archive changed during observation')
    result = inventory(run.stdout)
    result.update(archive=str(a.archive.resolve()), archive_sha256=before,
                  objdump=str(a.objdump.resolve()),
                  tool_version=subprocess.check_output([str(a.objdump), '--version'], text=True).splitlines()[0])
    with a.output.open('x') as stream:
        json.dump(result, stream, indent=2)
        stream.write('\n')
    print(f"scheduler relocations={len(result['scheduler_references'])} indirect sites={len(result['indirect_sites'])}")


if __name__ == '__main__':
    main()
