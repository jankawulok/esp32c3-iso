#!/usr/bin/env python3
"""Host checks for fail-closed allocation freeze and explicit clean release."""
import os,subprocess,tempfile
from pathlib import Path
r=Path(__file__).resolve().parents[1]/'components/c3_cis_re'
with tempfile.TemporaryDirectory(prefix='c3-activity-guard-') as d:
    binary=str(Path(d)/'test')
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
        '-DC3_CIS_RE_ACTIVITY_ALLOC_GUARD=1',
        *['-I'+str(r/p) for p in ('tests/controller_poll_stubs','tests/host','include','priv_include')],
        str(r/'tests/test_activity_guard.c'),'-o',binary],check=True)
    subprocess.run([binary],check=True)

    sa_binary=str(Path(d)/'test_standalone')
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
        '-DC3_CIS_RE_ACTIVITY_ALLOC_GUARD=1','-DC3_CIS_RE_STANDALONE_STREAM=1',
        *['-I'+str(r/p) for p in ('tests/controller_poll_stubs','tests/host','include','priv_include')],
        str(r/'tests/test_activity_guard.c'),'-o',sa_binary],check=True)
    subprocess.run([sa_binary],check=True)

    acl_binary=str(Path(d)/'acl')
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
        '-DC3_CIS_RE_ACTIVITY_ALLOC_GUARD=1','-DC3_CIS_RE_ACL_ALLOC_FREEZE_PROBE=1',
        *['-I'+str(r/p) for p in ('tests/controller_poll_stubs','tests/host','include','priv_include')],
        str(r/'tests/test_acl_activity_guard.c'),str(r/'c3_coex_identity.c'),'-o',acl_binary],check=True)
    subprocess.run([acl_binary],check=True)

    for base in (2,3):
        radio=str(Path(d)/f'radio{base}')
        subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
            '-DC3_CIS_RE_ACTIVITY_ALLOC_GUARD=1','-DC3_CIS_RE_ACL_RADIO_SCOPE=1',
            '-DC3_CIS_RE_ACL_BIS_SINGLE_PROBE=1',
            f'-DC3_CIS_RE_DUAL_RECORD_BASE={base}','-DC3_CIS_RE_DUAL_BIS_RECOVERY=1',
            *['-I'+str(r/p) for p in ('tests/controller_poll_stubs','tests/host','include','priv_include')],
            str(r/'tests/test_acl_radio_scope.c'),str(r/'c3_coex_identity.c'),
            str(r/'c3_radio_jobs.c'),'-o',radio],check=True)
        subprocess.run([radio],check=True)
