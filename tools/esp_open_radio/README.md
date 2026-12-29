# Imported Bench Tools from `esp-open-radio`

Standalone host-side BLE sniffer, link-layer spec-check, and download-mode radio register tools imported from [simantic-dev/esp-open-radio](https://github.com/simantic-dev/esp-open-radio) at commit `3e1e82af4b52d67455e9db253711a906b88e9741` (`2026-12-29`).

All files in this directory are licensed under the **MIT License** (see [`LICENSE.MIT`](LICENSE.MIT), Copyright 2026 The esp-open-radio contributors).

See [`docs/reverse_engineering/esp_open_radio_audit.md`](../../docs/reverse_engineering/esp_open_radio_audit.md) for the full technical audit and how these tools apply to `esp32c3-iso`.

## Tools

| Script | Purpose | Dependencies |
| --- | --- | --- |
| `sniff.py` | Minimal CLI client for Nordic nRF Sniffer for BLE (scans `ADV_*` and `ADV_EXT_IND` without Wireshark GUI). | `pyserial` |
| `sniff_follow.py` | Follows a BLE advertiser on nRF Sniffer, decodes `CONNECT_IND` / LLCP / ATT / `SN` / `NESN` / `MD` / `T_IFS` to JSONL, and prints an air summary. | `pyserial` |
| `sniffed_pcap.py` | Converts `sniff_follow.py` JSONL captures to Wireshark `LINKTYPE_BLUETOOTH_LE_LL_WITH_PHDR` (256) `.pcap` (adapted to be standalone; optional `--devices FILE`). | stdlib |
| `spec_check.py` | Checks `sniff_follow.py` JSONL captures against BLE Core Spec ARQ rules (`R1` retransmit, `R2` `SN` toggle, `R3` duplicate notify) and `R4` `T_IFS = 150 ± 3 µs`. | stdlib |
| `sn_reuse.py` | Lists every unacknowledged DUT PDU that was not cleanly retransmitted, with surrounding frame context (`--selftest` built in). | stdlib |
| `violation_context.py` | Prints `±N` connection events around each `spec_check.py` `R1`/`R3` violation. | stdlib |
| `phy_poke.py` | Reads/writes ESP32-C3 (and S3/C6/C5/S31) analog-I2C blocks (`0x61..0x6D`) and radio MMIO (`0x60006000`, `0x6001C000`, etc.) in ROM download mode with no firmware. | `esptool` |

## Quick Examples

```bash
# Scan advertising channels on an nRF52840 dongle flashed with nRF Sniffer firmware
python3 tools/esp_open_radio/sniff.py /dev/cu.usbmodemXXXX 10 C3-BIS

# Follow a connection, validate ARQ/T_IFS, and export to Wireshark PCAP
python3 tools/esp_open_radio/sniff_follow.py /dev/cu.usbmodemXXXX 3c:84:27:af:3d:e8 30 /tmp/cap.jsonl
python3 tools/esp_open_radio/spec_check.py /tmp/cap.jsonl
python3 tools/esp_open_radio/sniffed_pcap.py /tmp/cap.jsonl /tmp/cap.pcap

# Inspect ESP32-C3 analog-I2C synthesizer blocks in ROM download mode
python3 tools/esp_open_radio/phy_poke.py /dev/cu.usbmodem13201 state -- pu pll ckgen rfrx txrf -- dump 62 63
```
