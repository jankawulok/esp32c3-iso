#!/usr/bin/env python3
"""Host check of experimental stereo pairing, not radio or decoder behavior."""
from pathlib import Path
import os
import subprocess
import tempfile
root = Path(__file__).resolve().parents[1]
source = root / 'examples/bis_player/main'
with tempfile.TemporaryDirectory(prefix='c3-audio-pair-') as tmp:
    binary = str(Path(tmp) / 'pair')
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-I' + str(source),
                    str(source / 'controller_audio_pair.c'),
                    str(root / 'tools/tests/controller_audio_pair_test.c'), '-o', binary], check=True)
    subprocess.run([binary], check=True)
print('Controller audio pairing: wrap, independent channels, duplicate, stale and bounds PASS')
