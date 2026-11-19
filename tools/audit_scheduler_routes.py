#!/usr/bin/env python3
"""Recover scheduler IP table slots and candidate ROM consumers from original artifacts.
Candidates based on matching load offsets are NOT verified pointer dataflow.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--ip-object',required=True,type=Path)
    p.add_argument('--rom',required=True,type=Path)
    p.add_argument('--objdump',required=True,type=Path)
    p.add_argument('--output',required=True,type=Path)
    a=p.parse_args()
    if a.output.exists():p.error('select a new evidence output')
    inputs=[a.ip_object,a.rom]
    hashes={str(f.resolve()):hashlib.sha256(f.read_bytes()).hexdigest() for f in inputs}
    reloc=subprocess.check_output([str(a.objdump),'-r',str(a.ip_object)],text=True)
    routes={}
    for line in reloc.splitlines():
        m=re.match(r'([0-9a-f]+)\s+R_RISCV_32\s+(r_sch_\w+)$',line)
        if m:routes[int(m[1],16)]=dict(offset=int(m[1],16),symbol=m[2],candidates=[])
    dis=subprocess.check_output([str(a.objdump),'-d',str(a.rom)],text=True)
    function=''
    for line in dis.splitlines():
        m=re.match(r'[0-9a-f]+ <([^>]+)>:',line)
        if m:function=m[1]
        m=re.search(r'\blw\s+(\w+),(-?\d+)\((\w+)\)',line)
        if m and int(m[2]) in routes:
            routes[int(m[2])]['candidates'].append(dict(function=function,instruction=line.strip()))
    for f in inputs:
        if hashlib.sha256(f.read_bytes()).hexdigest()!=hashes[str(f.resolve())]:
            raise RuntimeError('input changed during audit')
    result=dict(sha256=hashes,routes=list(routes.values()),
                limitations='Load-offset candidates only; verify pointer origin and call ABI before interception. No code or live state modified.')
    with a.output.open('x') as out:json.dump(result,out,indent=2);out.write('\n')
    print(f'IP routes={len(routes)}, candidate loads={sum(len(r["candidates"]) for r in routes.values())}')


if __name__=='__main__':main()
