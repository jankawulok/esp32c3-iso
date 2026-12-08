#!/usr/bin/env python3
"""Mailbox protocol check; controller, clock, capture and predicate are substitutes."""
import os
from pathlib import Path
import subprocess
import tempfile
r=Path(__file__).resolve().parents[1]/'components/c3_cis_re'
with tempfile.TemporaryDirectory(prefix='c3-controller-acl-') as d:
    binary=str(Path(d)/'mailbox')
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-DC3_CIS_RE_ACL_CONTROLLER_NOOP=0','-Wall','-Wextra','-Werror',
        *['-I'+str(r/p) for p in ('tests/controller_acl_stubs','tests/controller_poll_stubs','tests/host','include','priv_include','schedulers/common/include','schedulers/rt_flat/include')],
        '-include',str(r/'tests/controller_acl_stubs/ctrl_host.h'),
        str(r/'tests/test_controller_acl_preflight.c'),str(r/'c3_acl_controller_preflight.c'),
        '-o',binary],check=True)
    subprocess.run([binary],check=True)
