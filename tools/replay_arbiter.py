#!/usr/bin/env python3
"""Compare decoded JSONL observations with the C shadow; no device access.
Input must identify provenance. Label synthetic fixtures honestly: matching
fixtures are not captured native scheduler evidence. See arbiter shadow notes.
"""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def integer(value, maximum):
    if type(value) is not int or not 0 <= value <= maximum:
        raise ValueError('integer outside field range')
    return str(value)


def boolean(value):
    if type(value) is not bool:
        raise ValueError('expected boolean')
    return 'true' if value else 'false'


def request(value):
    return '{.start_hus=' + integer(value['start_hus'], (625 << 28)-1) + \
        'ULL,.duration_hus=' + integer(value['duration_hus'], 0xffffffff) + \
        ',.priority=' + integer(value['priority'], 255) + '}'


def observation(value):
    if value['provenance'] not in ('synthetic', 'native-capture'):
        raise ValueError('provenance must be synthetic or native-capture')
    complete = boolean(value['complete'])
    if not value['complete']:
        return '{.complete=false}'
    pending = value['pending']
    if type(pending) is not list or len(pending) > 8:
        raise ValueError('pending list must contain at most eight entries')
    active = value['active']
    observed = value['observed']
    fields = ['.complete='+complete,
              '.victim_transfer_observed='+boolean(value['victim_transfer_observed']),
              '.candidate='+request(value['candidate']),
              '.count='+str(len(pending)),
              '.has_active='+boolean(active is not None),
              '.pending={'+(','.join(map(request, pending)) or '{0}')+'}',
              '.observed_allowed='+boolean(observed['allowed'])]
    if active is not None:
        fields.append('.active='+request(active))
    for field, val, maximum in (
        ('mode', value['mode'], 3), ('prog_delay', value['prog_delay'], 255),
        ('latest_coarse', value['latest_coarse'], 0xfffffff),
        ('now_coarse', value['now_coarse'], 0xfffffff),
        ('now_fine', value['now_fine'], 624),
        ('observed_start_hus', observed['start_hus'], (625 << 28)-1),
        ('observed_displaced_mask', observed['displaced_mask'], 255)):
        fields.append('.'+field+'='+integer(val, maximum)+'ULL')
    return '{'+','.join(fields)+'}'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('jsonl', type=Path)
    args = parser.parse_args()
    rows = []
    try:
        with args.jsonl.open() as stream:
            for line in stream:
                if not line.strip():
                    continue
                if len(rows) == 4096:
                    raise ValueError('at most 4096 observations per replay')
                value = json.loads(line)
                rows.append((value['provenance'], observation(value)))
        if not rows:
            raise ValueError('no observations')
    except (KeyError, TypeError, ValueError) as error:
        parser.error(f'record {len(rows)+1}: {error}')
    root = Path(__file__).resolve().parents[1] / 'components/c3_cis_re'
    with tempfile.TemporaryDirectory(prefix='c3-arbiter-replay-') as directory:
        tmp = Path(directory)
        source = tmp/'replay.c'
        source.write_text('#include "c3_iso_arbiter_shadow.h"\n#include <stdio.h>\n'
            'static const c3_iso_shadow_observation_t rows[]={' +
            ','.join(row[1] for row in rows) + '};\n'
            'int main(void){unsigned mismatches=0,uncompared=0;'
            'for(unsigned i=0;i<sizeof rows/sizeof rows[0];i++){'
            'c3_iso_shadow_comparison_result_t r;'
            'if(!c3_iso_shadow_compare(&rows[i],&r))return 2;'
            'printf("%u %u %u\\n",i+1,r.classification,r.differences);'
            'mismatches+=r.classification==C3_ISO_COMPARE_MISMATCH;'
            'uncompared+=r.classification<C3_ISO_COMPARE_MATCH;}'
            'return mismatches?1:(uncompared?2:0); }\n')
        executable = tmp/'replay'
        subprocess.run(['clang', '-std=c11', '-Wall', '-Wextra', '-Werror',
            '-I'+str(root/'include'), '-I'+str(root/'priv_include'),
            '-I'+str(root/'schedulers/common/include'),
            '-I'+str(root/'schedulers/common/priv_include'),
            '-I'+str(root/'schedulers/global_mode_b/include'),
            '-I'+str(root/'schedulers/global_mode_b/priv_include'),
            str(source), str(root/'schedulers/global_mode_b/c3_iso_arbiter_shadow.c'),
            str(root/'schedulers/common/c3_iso_scheduler.c'), '-o', str(executable)], check=True)
        result = subprocess.run([str(executable)], capture_output=True, text=True)
        labels = ('INCOMPLETE', 'UNSUPPORTED', 'MATCH', 'MISMATCH')
        for line in result.stdout.splitlines():
            index, classification, differences = map(int, line.split())
            print(f'{index}: {rows[index-1][0]} {labels[classification]} differences={differences}')
        print('Comparison only; provenance is supplied by the input, not authenticated.')
        return result.returncode


if __name__ == '__main__':
    raise SystemExit(main())
