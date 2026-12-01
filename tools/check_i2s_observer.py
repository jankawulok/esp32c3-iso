#!/usr/bin/env python3
"""Host event-order tests, not an RTOS concurrency/driver hardware simulation."""
from pathlib import Path
import subprocess
import tempfile
import importlib.util
root=Path(__file__).resolve().parents[1]
c=root/'components/c3_cis_re'
spec=importlib.util.spec_from_file_location('instrument',c/'tools/instrument_i2s.py')
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
with tempfile.TemporaryDirectory(prefix='c3-i2s-observer-') as d:
    tmp=Path(d);(tmp/'freertos').mkdir()
    (tmp/'esp_attr.h').write_text('#define IRAM_ATTR\n')
    (tmp/'freertos/FreeRTOS.h').write_text('''#pragma once
#include <stddef.h>
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
#define portENTER_CRITICAL_ISR(p) ((void)(p))
#define portEXIT_CRITICAL_ISR(p) ((void)(p))
''')
    (tmp/'freertos/task.h').write_text('''#pragma once
typedef void *TaskHandle_t;
static inline TaskHandle_t xTaskGetCurrentTaskHandle(void) { return (void *)1; }
''')
    exe=tmp/'test'
    subprocess.run(['clang','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
        '-I'+str(tmp),'-I'+str(c/'include'),'-I'+str(c/'priv_include'),str(c/'c3_bis_i2s_observer.c'),
        str(c/'c3_bis_playout_model.c'),str(c/'tests/test_i2s_observer.c'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
# Rejection is testable without the SDK or modifying its source.
try:m.instrument(b'unreviewed SDK bytes')
except ValueError:pass
else:raise AssertionError('unreviewed source accepted')
print('I2S observer: PASS (host event order, not hardware/concurrency)')
