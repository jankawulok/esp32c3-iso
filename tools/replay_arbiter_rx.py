#!/usr/bin/env python3
"""Replay one boot's opt-in c3_arb_rx_* task log through the actual C adapter.
No serial/device access. Missing rows stay INCOMPLETE; duplicate rows are refused
rather than merged across boots. Provenance is supplied, not authenticated.
"""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile
from replay_arbiter import boolean, integer

PATTERNS = {
    'replay': r'mask=(\d+) lifecycle_class=(\d+) insertion_compared=0',
    'identity': r'object=([0-9a-fA-F]+) expected=([0-9a-fA-F]+)/([0-9a-fA-F]+) published=([0-9a-fA-F]+)/([0-9a-fA-F]+) pop=([0-9a-fA-F]+)/([0-9a-fA-F]+)',
    'time': r'anchor=(\d+) duration=(\d+) priority=(\d+) callback=(\d+),(\d+) delay=(\d+) slots=(\d+)/(\d+) complete=([01]) eof=([01]) retired=([01])',
    'remove': r'before=([0-9a-fA-F]+) after=([0-9a-fA-F]+) rc=(\d+)',
    'queue': r'stage=([0-3]) consumer=(\d+) producer=(\d+) count=(\d+) valid=(\d+)',
}


def parse(lines):
    records = {}
    for line_number, line in enumerate(lines, 1):
        if len(line) > 16384:
            raise ValueError(f'line {line_number}: exceeds 16 KiB')
        marker = re.search(r'c3_arb_rx_(replay|identity|time|remove|queue): (.*)', line.strip())
        if not marker:
            continue
        kind, body = marker.groups()
        match = re.fullmatch(r'attempt=(\d+) ' + PATTERNS[kind], body)
        if not match:
            raise ValueError(f'line {line_number}: malformed {kind} row')
        raw = match.groups()
        attempt = int(raw[0])
        integer(attempt, 0xffffffff)
        if attempt not in records and len(records) >= 4096:
            raise ValueError('at most 4096 attempts')
        fields = raw[1:]
        values = tuple(int(x, 16 if kind == 'identity' or (kind == 'remove' and i < 2) else 10)
                       for i, x in enumerate(fields))
        key = f'queue{values[0]}' if kind == 'queue' else kind
        row = records.setdefault(attempt, {})
        if key in row:
            raise ValueError(f'line {line_number}: duplicate attempt/stage; use one boot per file')
        row[key] = values
    if not records:
        raise ValueError('no RX receipt rows')
    return records


def initializer(row):
    required = {'replay', 'identity', 'time', 'remove', 'queue0', 'queue1', 'queue2', 'queue3'}
    if not required.issubset(row):
        return '{.complete=false}'
    mask, classification = row['replay']
    integer(mask, 31)
    integer(classification, 3)
    t = row['time']
    names = ('request.start_hus', 'request.duration_hus', 'request.priority',
             'callback_coarse', 'callback_fine', 'prog_delay', 'publication_slot', 'pop_slot')
    # Preserve invalid-but-representable values for the C adapter to classify.
    maxima = ((625 << 28)-1, 0xffffffff, 255, 0xffffffff, 0xffffffff, 255, 255, 255)
    fields = ['.' + name + '=' + integer(value, limit) + 'ULL'
              for name, value, limit in zip(names, t[:8], maxima)]
    fields += ['.complete=' + boolean(mask == 31 and t[8] == 1),
               '.eof_seen=' + boolean(t[9] == 1), '.retired=' + boolean(t[10] == 1)]
    for name, value in zip(('object', 'expected_callback', 'expected_token', 'published_callback',
                            'published_token', 'pop_callback', 'pop_token'), row['identity']):
        fields.append('.' + name + '=' + integer(value, 0xffffffff) + 'ULL')
    for name, value in zip(('remove_before', 'remove_after', 'remove_rc'), row['remove']):
        fields.append('.' + name + '=' + integer(value, 0xffffffff) + 'ULL')
    for index, name in enumerate(('publish_before', 'publish_after', 'pop_before', 'pop_after')):
        fields.append('.' + name + '={' + ','.join(integer(x, 255) for x in row[f'queue{index}'][1:]) + '}')
    return '{' + ','.join(fields) + '}'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--provenance', required=True, choices=('synthetic', 'native-capture'))
    args = parser.parse_args()
    try:
        with args.log.open() as stream:
            records = parse(stream)
        rows = [initializer(row) for row in records.values()]
    except (OSError, ValueError) as error:
        parser.error(str(error))
    root = Path(__file__).resolve().parents[1] / 'components/c3_cis_re'
    with tempfile.TemporaryDirectory(prefix='c3-rx-replay-') as directory:
        source = Path(directory) / 'replay.c'
        source.write_text('#include "c3_sched_bridge.h"\n#include <stdio.h>\n'
            'static const c3_iso_shadow_rx_receipt_t rows[]={' + ','.join(rows) + '};\n'
            'static c3_sched_bridge_t scratch,workspace;\n'
            'int main(void){unsigned mismatch=0,incomplete=0;'
            'for(unsigned i=0;i<sizeof rows/sizeof rows[0];i++){'
            'unsigned c=c3_sched_bridge_rx_replay(&rows[i],&scratch,&workspace);printf("%u\\n",c);'
            'mismatch+=c==3;incomplete+=c<2;}return mismatch?1:(incomplete?2:0);}\n')
        executable = Path(directory) / 'replay'
        subprocess.run(['clang', '-std=c11', '-Wall', '-Wextra', '-Werror',
                        '-I'+str(root/'include'), '-I'+str(root/'priv_include'),
                        '-I'+str(root/'schedulers/common/include'),
                        '-I'+str(root/'schedulers/common/priv_include'),
                        '-I'+str(root/'schedulers/global_mode_b/include'),
                        '-I'+str(root/'schedulers/global_mode_b/priv_include'),
                        str(source), str(root/'schedulers/global_mode_b/c3_iso_arbiter_shadow.c'),
                        str(root/'schedulers/common/c3_iso_scheduler.c'),
                        str(root/'schedulers/global_mode_b/c3_sched_bridge.c'),
                        str(root/'schedulers/global_mode_b/c3_sched_native_event.c'),
                        str(root/'schedulers/global_mode_b/c3_sched_events.c'), '-o', str(executable)], check=True)
        result = subprocess.run([str(executable)], text=True, capture_output=True, check=False)
    labels = ('INCOMPLETE', 'UNSUPPORTED', 'MATCH', 'MISMATCH')
    classifications = result.stdout.splitlines()
    if len(classifications) != len(records) or result.returncode not in (0, 1, 2):
        parser.error('C replay failed or emitted incomplete results')
    for (attempt, row), classification in zip(records.items(), classifications):
        c = int(classification)
        reported = row.get('replay', (0, None))[1]
        print(f'attempt={attempt} {args.provenance} {labels[c]} reported={reported} insertion_compared=0')
    print('Lifecycle consistency only; no insertion/timer takeover or RF proof.')
    return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
