#!/usr/bin/env python3
"""Run actual PCM lifecycle code with test-only SDK shims; no RTOS/DMA proof."""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
c=root/'components/c3_cis_re'
with tempfile.TemporaryDirectory(prefix='c3-pcm-recovery-') as d:
    for buffers in (2,3,4):
        exe=Path(d)/f'recovery-{buffers}'
        subprocess.run(['clang','-std=c11','-Wall','-Wextra','-Werror',
            '-fsanitize=address,undefined','-DC3_CIS_RE_I2S_WRITE_TRACE=0',
            f'-DC3_CIS_RE_I2S_DMA_BUFFERS={buffers}',
            '-DC3_CIS_RE_PCM_PREBUFFER_FRAMES=1',
            '-I'+str(c/'tests/pcm_output_stubs'),'-I'+str(c/'include'),'-I'+str(c/'priv_include'),
            str(c/'tests/test_pcm_output_recovery.c'),str(c/'c3_bis_pcm_tracking.c'),
            '-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
    for ppm in (0,29,-29):
        exe=Path(d)/f'presentation-start-{ppm}'
        subprocess.run(['clang','-std=c11','-Wall','-Wextra','-Werror',
            '-fsanitize=address,undefined','-DC3_CIS_RE_I2S_WRITE_TRACE=0',
            '-DC3_CIS_RE_I2S_PRESENTATION_START=1',f'-DC3_CIS_RE_I2S_START_RATE_PPM={ppm}','-DC3_CIS_RE_I2S_DMA_BUFFERS=2',
            '-DC3_CIS_RE_PCM_PREBUFFER_FRAMES=1',
            '-I'+str(c/'tests/pcm_output_stubs'),'-I'+str(c/'include'),'-I'+str(c/'priv_include'),
            str(c/'tests/test_pcm_presentation_start.c'),str(c/'c3_bis_pcm_tracking.c'),
            str(c/'c3_bis_playout_model.c'),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
    for center in (0,1):
        exe=Path(d)/f'auto-rate-{center}'
        subprocess.run(['clang','-std=c11','-Wall','-Wextra','-Werror',
            '-fsanitize=address,undefined','-DC3_CIS_RE_I2S_WRITE_TRACE=1',
            '-DC3_CIS_RE_I2S_PRESENTATION_START=1','-DC3_CIS_RE_I2S_AUTO_RATE=1',
            f'-DC3_CIS_RE_I2S_RATE_CENTER={center}','-DC3_CIS_RE_I2S_START_RATE_PPM=0','-DC3_CIS_RE_I2S_DMA_BUFFERS=2',
            '-DC3_CIS_RE_PCM_PREBUFFER_FRAMES=1',
            '-I'+str(c/'tests/pcm_output_stubs'),'-I'+str(c/'include'),'-I'+str(c/'priv_include'),
            str(c/'tests/test_pcm_auto_rate.c'),str(c/'c3_bis_pcm_tracking.c'),
            str(c/'c3_bis_playout_model.c'),str(c/'c3_bis_i2s_rate_plan.c'),
            str(c/'c3_bis_rate_feedback.c'),str(c/'c3_bis_rate_center.c'),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],check=True)
print('PCM recovery/presentation start: PASS (host lifecycle/failure injection; not hardware/concurrency)')
