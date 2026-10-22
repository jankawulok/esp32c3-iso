#!/usr/bin/env python3
"""Check a bounded controller-BIS UART capture against raw expected LC3 frames.

Input frames are supplied externally; vendor audio/firmware and logs stay out
of this repository. This verifies one packet and cleanup, not loss rate/timing.
"""
import argparse
import hashlib
from pathlib import Path
import re


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    parser.add_argument('frames', type=Path, help='concatenated fixed-size raw LC3 frames')
    parser.add_argument('--frame-size', type=int, default=100)
    args = parser.parse_args()
    log = args.capture.read_text(errors='replace')
    frames = args.frames.read_bytes()
    if args.frame_size <= 0 or not frames or len(frames) % args.frame_size:
        parser.error('expected frames must have a positive integral frame count')
    report = re.search(r'c3_acl_ctrl_rx: packets=(\d+) bad=(\d+) copied=(\d+)', log)
    if not report or int(report[1]) < 1 or int(report[2]) or int(report[3]) != args.frame_size:
        raise SystemExit('FAIL: missing valid packet or unexpected packet shape')
    required = ('published=1 EOF=1 retired=1 fault=0',
                'release=1 all_nodes_retired=1 restored=1')
    if any(value not in log for value in required) or re.search(r'fault=1|fault latched|Guru Meditation|assert failed', log):
        raise SystemExit('FAIL: unconfirmed cleanup or controller fault')
    connected = log.find('ACL connected;')
    disconnected = log.find('ACL disconnected;', connected + 1)
    if connected < 0 or not connected < report.start() < disconnected:
        raise SystemExit('FAIL: packet not bracketed by ACL connection and disconnect')
    dump = bytearray()
    for line in log[report.end():].splitlines():
        match = re.search(r'c3_acl_ctrl_rx: ((?:[0-9a-fA-F]{2} ?)+)$', line)
        if match:
            dump.extend(bytes.fromhex(match[1]))
            if len(dump) >= args.frame_size:
                break
    packet = bytes(dump[:args.frame_size])
    matches = sum(packet == frames[i:i + args.frame_size]
                  for i in range(0, len(frames), args.frame_size))
    if len(packet) != args.frame_size or not matches:
        raise SystemExit('FAIL: received payload differs from supplied source frames')
    print(f'PASS: {len(packet)} bytes bit-exact, ACL connected, queue/backing/lease retired')
    print(f'payload_sha256={hashlib.sha256(packet).hexdigest()} source_matches={matches}')


if __name__ == '__main__':
    main()
