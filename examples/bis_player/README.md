# BIS player

Working integration example for one selected BIS, with optional LC3 and I2S output. The public application layer in `native_bis_app.c` uses the official ISO header. Receiver startup/orchestration is in `main.c`.

Default format: 48kHz/10ms, one selected mono BIS; packed stereo in one BIS is supported when admitted by BASE. Select BIS2 with `-DC3_SAMPLE_BIS_INDEX=2`. Default selection chooses the first compatible periodic broadcast (`C3_CIS_RE_FIRST_BROADCAST=ON`). To filter ID0x123456, use `-DC3_CIS_RE_FIRST_BROADCAST=OFF -DC3_CIS_RE_BROADCAST_ID=1193046`.

DAC wiring: WS GPIO1, BCLK GPIO2, DATA GPIO3, gain GPIO4 low (12dB on the tested MAX amplifier). PCM gain is unity, startup prebuffer one frame, DMA two5ms buffers. Adapt to your board before flashing.

`receiver_defaults.cmake` is the normal single-BIS profile. The two-BIS experiment is deliberately disabled. Stock ISO must remain disabled. `sdkconfig.defaults` pins the tested NimBLE/controller configuration, including silicon minimum revision0.3.

Radio callbacks are allocation-free; codec setup occurs in task context outside packet callbacks. The codec is an external dependency. Accurate ISO presentation timestamps, concurrent control ACL and native two-channel public delivery are not implemented.
