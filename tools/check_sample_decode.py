#!/usr/bin/env python3
"""Check borrowed-frame copying, PLC and drain/overflow receipts; no radio."""
from pathlib import Path
import os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]
app=root/'examples/bis_player'
with tempfile.TemporaryDirectory(prefix='c3-decode-') as tmp:
    binary=str(Path(tmp)/'decode')
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror','-pthread',
        '-DC3_SAMPLE_DECODE_WORKER=1','-I'+str(app/'tests/stubs'),'-I'+str(app/'main'),
        '-I'+str(root/'components/c3_cis_re/include'),'-I'+str(root/'components/c3_cis_re/priv_include'),str(app/'tests/test_decode_worker.c'),
        str(app/'main/decode_worker.c'),'-o',binary],check=True)
    for case in ('clean','mono','overflow'):subprocess.run([binary,case],check=True)
