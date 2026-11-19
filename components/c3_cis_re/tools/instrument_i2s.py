#!/usr/bin/env python3
"""Pinned, build-local I2S write observer. Never modifies SDK source."""
import hashlib
from pathlib import Path
import sys
EXPECTED='7bfc9633a327eb2b04b9c0b9d8c97bc387215ed32e9c3a19a0ca84f911b0a362'
def instrument(raw):
    if hashlib.sha256(raw).hexdigest()!=EXPECTED:
        raise ValueError('I2S source hash differs from reviewed revision; re-audit before instrumentation')
    text=raw.decode()
    needle='        memcpy(data_ptr, src_byte, bytes_can_write);'
    if text.count(needle)!=1:raise ValueError('write-copy site is ambiguous')
    declarations='''
/* Component-owned observation contract; no private ABI crosses this boundary. */
extern uint32_t c3_i2s_copy_begin(void *, void *, size_t, const void *, size_t);
extern void c3_i2s_copy_end(uint32_t);
'''
    marker='esp_err_t i2s_channel_write('
    if text.count(marker)!=1:raise ValueError('write entry is ambiguous')
    text=text.replace(marker,declarations+'\n'+marker)
    text=text.replace(needle,'''        uint32_t c3_copy_ticket = c3_i2s_copy_begin(handle, handle->dma.curr_ptr,
            handle->dma.rw_pos, src_byte, bytes_can_write);
'''+needle+'''
        c3_i2s_copy_end(c3_copy_ticket);''')
    return text
if __name__=='__main__':
    try:
        result=instrument(Path(sys.argv[1]).read_bytes())
        target=Path(sys.argv[2]);target.parent.mkdir(parents=True,exist_ok=True)
        target.write_text(result)
    except (ValueError,IndexError) as e:sys.exit(str(e))
