#!/usr/bin/env python3
"""Exercise one-use admission, expiry and unchanged unrelated-call behavior."""
import os,subprocess,tempfile
from pathlib import Path
r=Path(__file__).resolve().parents[1]/'components/c3_cis_re'
with tempfile.TemporaryDirectory(prefix='c3-admission-') as d:
    binary=str(Path(d)/'test')
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
        '-DC3_CIS_RE_RX_SCAN_ADMISSION=1',
        *['-I'+str(r/p) for p in ('tests/controller_poll_stubs','tests/host','include','priv_include')],
        str(r/'tests/test_rx_admission.c'),'-o',binary],check=True)
    subprocess.run([binary],check=True)

    shadow=str(Path(d)/'shadow')
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
        '-DC3_CIS_RE_RX_SCAN_ADMISSION=1','-DC3_CIS_RE_ACL_ADMISSION_SHADOW=1',
        '-DC3_CIS_RE_ACL_ALLOC_FREEZE_PROBE=1','-DC3_CIS_RE_ACTIVITY_ALLOC_GUARD=1',
        '-DC3_CIS_RE_DUAL_RECORD_BASE=3','-DC3_CIS_RE_DUAL_BIS_RECOVERY=1',
        *['-I'+str(r/p) for p in ('tests/controller_poll_stubs','tests/host','include','priv_include')],
        str(r/'tests/test_rx_admission.c'),str(r/'c3_coex_identity.c'),
        str(r/'c3_radio_jobs.c'),'-o',shadow],check=True)
    subprocess.run([shadow],check=True)
    radio=str(Path(d)/'radio')
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
        '-DC3_CIS_RE_RX_SCAN_ADMISSION=1','-DC3_CIS_RE_ACL_RADIO_SCOPE=1',
        *['-I'+str(r/p) for p in ('tests/controller_poll_stubs','tests/host','include','priv_include')],
        str(r/'tests/test_rx_admission.c'),'-o',radio],check=True)
    subprocess.run([radio],check=True)
