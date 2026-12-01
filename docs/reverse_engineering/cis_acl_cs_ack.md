# Method 1: Hijacked ACL Peripheral CS for 150 us T_IFS CIS ACKs

## Purpose and Scope

This document records the ROM instruction evidence backing `c3_cis_acl_cs.{h,c}`
(`C3_CIS_RE_CIS_ACL_CS_ACK`, default `OFF`) on ESP32-C3 rev3. On-air hardware
verification against a CIS peer remains pending while no ESP32-C3 board is
attached.

## ROM Disassembly Evidence (`esp32c3_rev3_rom.elf`)

Verified against `esp32c3_rev3_rom.elf` (SHA-256
`19ac22e08707df926fb0cf4c54795d4067b983fae8635f396ded173a6d78fc3c`):

1. **Selector `0x400` Control Structure (45 halfwords = 90 bytes/activity, CONFIRMED):**
   - `r_lld_con_start` (`0x4001b64a..0x4001c062`):
     - `CS[0]` (`+0`): low 5 bits = `FORMAT` (`0x02` Master / `0x03` Slave), upper bits carry coex/antenna control.
     - `CS[1]` (`+2`, `0x4001b950..0x4001b964`): `(0x0800u | (act_id & 0x1Fu))`.
     - `CS[2]` (`+4`, `0x4001b912..0x4001b922`): `(0x1100u | ((rx_phy & 3u) << 2) | (tx_phy & 3u))`.
     - `CS[6..7]` (`+12/+14`, `0x4001b968..0x4001b9b0`): Access Address (`SYNCWL`/`SYNCWH`).
     - `CS[8..9]` (`+16/+18`, `0x4001b9b4..0x4001b9f8`): CRCInit 24 bits (`+18` upper byte preserved).
     - `CS[11]` (`+22`, `0x4001b9fc..0x4001ba36`): Channel / hop control (`r_lld_con_evt_start_cbk` `0x4001ae7a..0x4001aeaa` updates low 6 bits `[5:0]` while preserving upper bits).
     - `CS[12]` (`+24`, `0x4001ba60..0x4001ba6c`): TX/RX `SN`/`NESN` state (`0` at init).
     - `CS[13]` (`+26`, `0x4001bac4..0x4001bad0`, `r_lld_con_evt_start_cbk` `0x4001aec8..0x4001af14`): Receive window size (`rx_win_us < 16384` direct; else `((rx_win_us + 624) / 625) | 0x8000`).
     - `CS[14]` (`+28`, `0x4001bfd2..0x4001bff8`): Raw EM byte offset `0x1400 + act_id * 126` (`ACLTXDESCPTR`).
     - `CS[17..19]` (`+34/+36/+38`, `0x4001bad4..0x4001bb46`): 5-byte channel map.
     - `CS[20]` (`+40`, `0x4001ba92..0x4001ba9c`): `RXMAXBUF` (`max_pdu`).
     - `CS[40]` (`+80`, `r_lld_con_evt_start_cbk` `0x4001ad16..0x4001ad2e`): 16-bit event counter.

2. **Selector `0x1400` TX Descriptor Ring (`9 * 14 = 126` bytes/activity, CONFIRMED):**
   - `r_lld_con_start` (`0x4001be68..0x4001bfc4`): initializes a circular descriptor list at `0x1400 + act_id * 126 + slot * 14`, with `TXDESC[0]` (`TXPTR`) carrying raw EM byte offset of next descriptor ORed with `0x8000` (`TXDONE`).
   - `r_lld_con_tx_prog` (`0x4001ab9a`) & `r_lld_con_tx_prog_new_packet` (`0x4001a8e2..0x4001ab22`): write `TXPHCE` at halfword `+1` (`0x4001aa38..0x4001aa42`), `TXDATAPTR` at halfword `+2` (`0x4001aa56..0x4001aa5c`), and clear bit 15 (`TXDONE`, `0x4001aaa6..0x4001aafc`) to arm hardware TX.

## Unknowns Requiring Live Silicon Bench Check

1. **`TXPHCE` bit 6 (`NPI = 1`) passthrough (UNKNOWN):** Whether C3 RW-BLE ACL TX hardware transmits bit 6 of `TXPHCE` (`0x0041`) unmodified at `T_IFS = 150 us` or masks bits `[7:5]`. If masked, `C3_CIS_ACK_MODE_ZERO_DATA` (`0x0000`, `LLID=00, NPI=0, Len=0`) avoids bit 6 cleanly when the CIS peer allows 0-byte unframed PDUs.
2. **RX `LLID = 0b00` delivery (UNKNOWN):** Whether C3 ACL RX delivers incoming `LLID = 0b00` unframed CIS PDUs with `CRC_OK` into the selector-`0x1000` RX descriptor without hardware filtering.
