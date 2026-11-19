#!/usr/bin/env python3
"""Compare one complete advisory route capture with a pinned ELF and relocation audit.

A difference identifies an installed override, not a fault or authorization to
patch. Even a complete match says nothing about callback ABI or quiescence.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

HEADER = re.compile(r'c3_sched_routes: IP=([0-9a-fA-F]+) modules=([0-9a-fA-F]+) timer_setter=([0-9a-fA-F]+) advisory=1')
ROW = re.compile(r'c3_sched_routes: offset=([0-9a-fA-F]+) target=([0-9a-fA-F]+)')


def capture(text):
    """Use the last header, never merge rows across boots/captures."""
    result = None
    for line in text.splitlines():
        h = HEADER.search(line)
        if h:
            result = dict(ip=int(h[1], 16), modules=int(h[2], 16),
                          timer_setter=int(h[3], 16), targets={})
            continue
        r = ROW.search(line)
        if r:
            if result is None:
                raise ValueError('route row before capture header')
            offset = int(r[1], 16)
            if offset in result['targets']:
                raise ValueError(f'duplicate route offset {offset:x}')
            result['targets'][offset] = int(r[2], 16)
    if result is None:
        raise ValueError('no advisory capture header')
    return result


def compare(observed, routes, symbols):
    expected = {r['offset']: r['symbol'] for r in routes}
    if len(expected) != len(routes) or set(observed['targets']) != set(expected):
        raise ValueError('route inventory incomplete, duplicated or incompatible')
    rows = []
    targets = [(offset, symbol, observed['targets'][offset])
               for offset, symbol in sorted(expected.items())]
    targets.append((None, 'r_rwip_timer_hus_set', observed['timer_setter']))
    for offset, symbol, value in targets:
        baseline = symbols.get(symbol)
        aliases = sorted(name for name, address in symbols.items() if address == value)
        state = ('INVALID' if value == 0 or value & 1 else
                 'UNRESOLVED' if baseline is None else
                 'MATCH' if baseline == value else 'DIFFERENT')
        rows.append(dict(offset=offset, initializer_symbol=symbol,
                         linked_symbol_address=baseline, observed=value,
                         observed_symbols=aliases, classification=state))
    return rows


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--capture', type=Path, required=True)
    p.add_argument('--routes', type=Path, required=True,
                   help='JSON from audit_scheduler_routes.py on pinned originals')
    p.add_argument('--elf', type=Path, required=True)
    p.add_argument('--nm', type=Path, required=True)
    a = p.parse_args()
    inputs = [a.capture, a.routes, a.elf]
    hashes = {str(f.resolve()): hashlib.sha256(f.read_bytes()).hexdigest() for f in inputs}
    try:
        observed = capture(a.capture.read_text())
        inventory = json.loads(a.routes.read_text())
        nm = subprocess.check_output([str(a.nm), '--defined-only', str(a.elf)], text=True)
        symbols = {}
        for line in nm.splitlines():
            match = re.fullmatch(r'([0-9a-fA-F]+)\s+\S\s+(\S+)', line)
            if match:
                name, address = match[2], int(match[1], 16)
                if name in symbols and symbols[name] != address:
                    # Ambiguous local names cannot establish a baseline.
                    symbols[name] = None
                elif name not in symbols:
                    symbols[name] = address
        rows = compare(observed, inventory['routes'], symbols)
        for f in inputs:
            if hashlib.sha256(f.read_bytes()).hexdigest() != hashes[str(f.resolve())]:
                raise ValueError('input changed during comparison')
    except (ValueError, KeyError) as e:
        p.error(str(e))
    print(json.dumps(dict(sha256=hashes, inventory_sha256=inventory.get('sha256'),
                          ip_table=observed['ip'], modules_table=observed['modules'],
                          rows=rows, limitations='Advisory comparison only; differences may be intentional patches. No ABI, quiescence or safe-handover claim.'), indent=2))


if __name__ == '__main__':
    main()
