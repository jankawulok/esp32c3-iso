#!/usr/bin/env python3
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'tools'))
import replay_arbiter_rx as replay

# Synthetic empty->slot15 publication->exact wrap pop, never hardware evidence.
ROWS = '''I (1) c3_arb_rx_replay: attempt=1 mask=31 lifecycle_class=2 insertion_compared=0
I (1) c3_arb_rx_identity: attempt=1 object=3fc80000 expected=40380000/00531101 published=40380000/00531101 pop=40380000/00531101
I (1) c3_arb_rx_time: attempt=1 anchor=10000 duration=1000 priority=5 callback=14,0 delay=2 slots=15/15 complete=1 eof=1 retired=1
I (1) c3_arb_rx_remove: attempt=1 before=3fc80000 after=00000000 rc=0
I (1) c3_arb_rx_queue: attempt=1 stage=0 consumer=15 producer=15 count=0 valid=0
I (1) c3_arb_rx_queue: attempt=1 stage=1 consumer=15 producer=0 count=1 valid=1
I (1) c3_arb_rx_queue: attempt=1 stage=2 consumer=15 producer=0 count=1 valid=1
I (1) c3_arb_rx_queue: attempt=1 stage=3 consumer=0 producer=0 count=0 valid=0
'''
class Replay(unittest.TestCase):
    def test_parse(self):
        row = replay.parse(ROWS.splitlines())[1]
        self.assertEqual(row['queue3'], (3, 0, 0, 0, 0))
        self.assertIn('.complete=true', replay.initializer(row))
        del row['queue2']
        self.assertEqual(replay.initializer(row), '{.complete=false}')

    def test_refuse(self):
        for text in (ROWS+ROWS, ROWS.replace('mask=31', 'mask=bogus'), ''):
            with self.assertRaises(ValueError):
                replay.parse(text.splitlines())
        row = replay.parse(ROWS.replace('priority=5', 'priority=256').splitlines())[1]
        with self.assertRaises(ValueError):
            replay.initializer(row)

    def test_actual_c_replay(self):
        # One executable verifies match, missing-stage, corrupt tuple and unknown
        # foreign owner independently; the on-device reported class is not trusted.
        texts = [ROWS, '\n'.join(ROWS.splitlines()[:-1]),
                 ROWS.replace('pop=40380000/00531101', 'pop=40380000/00531102'),
                 ROWS.replace('after=00000000', 'after=3fc90000')]
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)/'capture.log'
            path.write_text('\n'.join(text.replace('attempt=1 ', f'attempt={i+1} ')
                                      for i, text in enumerate(texts)))
            run = subprocess.run([sys.executable, str(ROOT/'tools/replay_arbiter_rx.py'),
                                  str(path), '--provenance', 'synthetic'], text=True, capture_output=True)
        self.assertEqual(run.returncode, 1, run.stderr)
        for i, expected in enumerate(('MATCH', 'INCOMPLETE', 'MISMATCH', 'UNSUPPORTED')):
            self.assertIn(f'attempt={i+1} synthetic {expected}', run.stdout)

if __name__ == '__main__':
    unittest.main()
