#!/usr/bin/env python3
"""Run real handoff policy with host substitutes, no controller or radio."""
import os
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[1]
c=root/'components/c3_cis_re'
with tempfile.TemporaryDirectory(prefix='c3-handoff-policy-') as directory:
    for no_reset,retained in ((0,0),(1,0),(1,1)):
        binary=str(Path(directory)/f'policy-{no_reset}-{retained}')
        subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
            f'-DC3_CIS_RE_HANDOFF_NO_RESET={no_reset}',
            f'-DC3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG={retained}',
            *['-I'+str(c/p) for p in ('tests/handoff_stubs','tests/host','tests/reacquire_stubs','include','priv_include')],
            str(c/'tests/test_handoff_policy.c'),str(c/'c3_bis_handoff.c'),'-o',binary],check=True)
        subprocess.run([binary],check=True)
