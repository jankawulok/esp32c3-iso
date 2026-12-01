#!/usr/bin/env python3
"""Bounded poll observer host checks; OS/manager are explicit substitutes."""
import os
from pathlib import Path
import subprocess
import tempfile
r=Path(__file__).resolve().parents[1]/'components/c3_cis_re'
with tempfile.TemporaryDirectory(prefix='c3-poll-host-') as d:
    binary=str(Path(d)/'poll')
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror','-DESP_PLATFORM=1','-DC3_CIS_RE_CONTROLLER_POLL_PROBE=1',
        *['-I'+str(r/p) for p in ('tests/controller_poll_stubs','tests/host','include','priv_include')],
        '-include',str(r/'tests/controller_poll_stubs/poll_host.h'),
        str(r/'tests/test_controller_poll.c'),str(r/'c3_controller_poll_probe.c'),
        '-o',binary],check=True)
    subprocess.run([binary],check=True)
