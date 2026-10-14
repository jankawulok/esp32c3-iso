# External-power playback investigation

2026-10-14: user reports audio stops immediately and the board LED flashes when C3 USB is unplugged, although 5V/VIN remains connected. External-power playback previously worked. Board/supply details are not yet known.

Comparisons performed:

1. Current asynchronous-progress firmware: fails external-power playback according to user.
2. Same firmware with the new progress logger skipping output when public `usb_serial_jtag_is_connected()` returns false: same failure. Guard discarded; not retained as a fix.
3. Rebuilt player from before asynchronous logging (e48cfc8 application source): same failure. This disproves asynchronous logging as a sufficient explanation, but does not isolate earlier changes or power faults.
4. Exact saved pre-migration BIS2 application image, SHA256 `8ef7b1a21b505c0a0653db6faec0806a854221f8257aab09133a36e6fad4a232`: installed and hash-verified; user confirms the same immediate audio stop/flashing LED without USB.

No brownout protection was disabled. CPU PM and BT modem sleep are already disabled. IDF USB connection monitoring only adjusts a PLL consumer reference count at disconnect; no direct disconnect reset was found in that hook. The VFS USB writer checks connection state. These observations do not prove the hardware supply is healthy or all console paths are nonblocking.

Source tree retains the asynchronous logger commit; temporary guard/rollback edits were restored. The installed saved image is older than repository HEAD. No firmware binaries or captures are committed.

Next: test power through the USB connector from a charger/power bank without a computer, with VIN disconnected. This separates USB power entry from a host/data dependency. Then capture uptime/reset cause across reconnection without RESET and inspect the board's power path/5V/3V3 and amplifier supply. Exact pre-migration binary failure rules out the new repository/logger as the sole cause; electrical fault vs a pre-existing headless firmware dependency remains UNKNOWN.

Follow-up: user confirms playback works from a USB charger without a computer. A computer/USB host is therefore not required for playback. VIN wiring/supply/power-entry behavior remains unresolved; user deferred it. Normal current-repository unlimited playback was restored after BIS tests; the saved legacy binary is no longer the installed image.
