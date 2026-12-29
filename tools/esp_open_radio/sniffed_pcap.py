#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
# Upstream: https://github.com/simantic-dev/esp-open-radio (commit 3e1e82af)
# Local adaptation: made standalone (default exports all packets; optional --devices FILE filters ADV packets).
"""sniff_follow.py JSONL capture -> pcap (LINKTYPE_BLUETOOTH_LE_LL_WITH_PHDR = 256) for Wireshark.
usage: sniffed_pcap.py IN.jsonl OUT.pcap [--devices FILE]
The sniffer does not deliver the CRC: three zero octets stand in for it, flagged as checked + valid when the sniffer said the CRC was good.
Time stamps are the sniffer's own microsecond clock (it wraps every 71 minutes; unwrapped here), not wall time."""
import json, pathlib, struct, sys

ADV_AA = bytes.fromhex("d6be898e")


def load_devices(path):
    return {
        bytes.fromhex(l.split()[0].replace(":", ""))[::-1]
        for l in pathlib.Path(path).read_text().splitlines()
        if l.strip() and not l.startswith("#")
    }


def keep_adv(pdu, ours):
    if pdu[:4] != ADV_AA:
        return True
    t, pl = pdu[4] & 0x0F, pdu[6:]
    if t in (0, 2, 4, 6):
        return pl[0:6] in ours
    if t in (1, 3, 5):
        return pl[0:6] in ours and pl[6:12] in ours
    return any(a in pl for a in ours)


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    in_path, out_path = sys.argv[1], sys.argv[2]
    ours = None
    if "--devices" in sys.argv:
        idx = sys.argv.index("--devices")
        if idx + 1 >= len(sys.argv):
            sys.exit("missing argument to --devices")
        ours = load_devices(sys.argv[idx + 1])

    rf = lambda ch: 0 if ch == 37 else 12 if ch == 38 else 39 if ch == 39 else ch + 1 if ch <= 10 else ch + 2
    base, last, n = 0, None, 0
    with open(in_path) as f, open(out_path, "wb") as o:
        o.write(struct.pack("<IHHiIII", 0xA1B2C3D4, 2, 4, 0, 0, 65535, 256))
        for l in f:
            e = json.loads(l)
            if "pl" not in e or "ts_us" not in e:
                continue
            if last is not None and e["ts_us"] < last - (1 << 31):
                base += 1 << 32
            last = e["ts_us"]
            t = e["ts_us"] + base
            pdu = bytes.fromhex(e["aa"])[::-1] + bytes([e["hdr"], e["len"]]) + bytes.fromhex(e["pl"]) + bytes(3)
            if ours is not None and not keep_adv(pdu[:-3], ours):
                continue
            flags = 0x0001 | 0x0002 | 0x0400 | (0x0800 if e["crc_ok"] else 0)
            pkt = struct.pack("<BbbBIH", rf(e["chan"]), e["rssi"], 0, 0, 0, flags) + pdu
            o.write(struct.pack("<IIII", t // 1000000, t % 1000000, len(pkt), len(pkt)) + pkt)
            n += 1
    print(n, "packets")


if __name__ == "__main__":
    main()
