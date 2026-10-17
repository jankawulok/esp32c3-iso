#!/usr/bin/env python3
"""Host checks for fail-closed allocation freeze and explicit clean release."""
import os,subprocess,tempfile
from pathlib import Path
r=Path(__file__).resolve().parents[1]/'components/c3_cis_re'
with tempfile.TemporaryDirectory(prefix='c3-activity-guard-') as d:
    binary=str(Path(d)/'test')
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
        '-DC3_CIS_RE_ACTIVITY_ALLOC_GUARD=1',
        *['-I'+str(r/p) for p in ('tests/controller_poll_stubs','tests/host','include')],
        str(r/'tests/test_activity_guard.c'),'-o',binary],check=True)
    subprocess.run([binary],check=True)
