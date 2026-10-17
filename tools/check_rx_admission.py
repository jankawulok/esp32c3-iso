#!/usr/bin/env python3
"""Exercise one-use admission, expiry and unchanged unrelated-call behavior."""
import os,subprocess,tempfile
from pathlib import Path
r=Path(__file__).resolve().parents[1]/'components/c3_cis_re'
with tempfile.TemporaryDirectory(prefix='c3-admission-') as d:
    binary=str(Path(d)/'test')
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
        '-DC3_CIS_RE_RX_SCAN_ADMISSION=1',
        *['-I'+str(r/p) for p in ('tests/controller_poll_stubs','tests/host','include')],
        str(r/'tests/test_rx_admission.c'),'-o',binary],check=True)
    subprocess.run([binary],check=True)
