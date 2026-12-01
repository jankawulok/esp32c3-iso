#!/usr/bin/env python3
"""C3 compile-only checks for legacy offload diagnostic exclusion; no flash."""
import argparse
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--build',type=Path,default=root/'examples/bis_player/build')
a=p.parse_args()
entries=json.loads((a.build/'compile_commands.json').read_text())
e=next(x for x in entries if Path(x['file']).name=='c3_task_handoff.c')
words=e.get('arguments') or shlex.split(e['command'])
flags=[w for w in words if w.startswith(('-I','-D','-m','-std=','@'))]
with tempfile.TemporaryDirectory(prefix='c3-task-handoff-guard-') as d:
    for enabled,coex in ((0,1),(1,1),(1,0)):
        header=Path(d)/'profile.h'
        header.write_text('#include "sdkconfig.h"\n#undef CONFIG_C3_CIS_RE_TASK_HANDOFF_PROBE\n'
            f'#define CONFIG_C3_CIS_RE_TASK_HANDOFF_PROBE {enabled}\n'
            '#undef CONFIG_ESP_COEX_ENABLED\n'+f'#define CONFIG_ESP_COEX_ENABLED {coex}\n')
        r=subprocess.run([words[0],*flags,'-Werror','-include',str(header),'-c',e['file'],
            '-o',str(Path(d)/'probe.o')],cwd=e['directory'],capture_output=True,text=True)
        if enabled and coex:
            assert r.returncode and 'conflicts with controller coexistence ownership' in r.stderr,r.stderr
        else:
            assert r.returncode==0,r.stderr
    c=root/'components/c3_cis_re'
    binary=str(Path(d)/'host-owner-guard')
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
        '-DCONFIG_C3_CIS_RE_TASK_HANDOFF_PROBE=1','-DCONFIG_ESP_COEX_ENABLED=0',
        *['-I'+str(c/x) for x in ('tests/handoff_stubs','tests/host','tests/reacquire_stubs','include','priv_include','tests')],
        '-include',str(c/'tests/task_handoff_host.h'),
        str(c/'tests/test_task_handoff_guard.c'),str(c/'c3_task_handoff.c'),'-o',binary],check=True)
    for case in ('empty','occupied','isr'):
        subprocess.run([binary,case],check=True)
print('Task offload guard: PASS (C3 compile only, no controller execution)')
