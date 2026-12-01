#!/usr/bin/env python3
"""BLE Nordic UART Service (NUS) serial console for ESP32-C3 BIS Audio Player."""

import argparse
import asyncio
import sys
from bleak import BleakClient, BleakScanner

NUS_SVC_UUID = "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
NUS_RX_UUID = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
NUS_TX_UUID = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"


async def find_device(name: str, address: str | None, timeout: float):
    if address:
        dev = await BleakScanner.find_device_by_address(address, timeout=timeout)
        if dev is not None:
            return dev

    def match(device, adv):
        if name and device.name and name.lower() in device.name.lower():
            return True
        uuids = [u.lower() for u in (adv.service_uuids or [])]
        return NUS_SVC_UUID in uuids

    return await BleakScanner.find_device_by_filter(match, timeout=timeout)


async def send_line(client: BleakClient, line: str) -> None:
    payload = (line.rstrip("\r\n") + "\n").encode("utf-8")
    for offset in range(0, len(payload), 20):
        await client.write_gatt_char(NUS_RX_UUID, payload[offset:offset + 20], response=False)


async def stdin_pump(client: BleakClient, stop_evt: asyncio.Event) -> None:
    loop = asyncio.get_running_loop()
    reader = asyncio.StreamReader()
    protocol = asyncio.StreamReaderProtocol(reader)
    try:
        await loop.connect_read_pipe(lambda: protocol, sys.stdin)
    except Exception:
        return
    while not stop_evt.is_set() and client.is_connected:
        read_task = asyncio.create_task(reader.readline())
        stop_task = asyncio.create_task(stop_evt.wait())
        done, pending = await asyncio.wait(
            {read_task, stop_task}, return_when=asyncio.FIRST_COMPLETED
        )
        for p in pending:
            p.cancel()
        if stop_task in done:
            break
        raw = read_task.result()
        if not raw:
            break
        text = raw.decode("utf-8", errors="replace").strip()
        if text:
            await send_line(client, text)


async def run(args: argparse.Namespace) -> int:
    print(f"Scanning for '{args.name}' / NUS ({NUS_SVC_UUID})...", file=sys.stderr, flush=True)
    dev = await find_device(args.name, args.address, args.scan_timeout)
    if dev is None:
        print("Device not found.", file=sys.stderr, flush=True)
        return 1

    print(f"Connecting to {dev.name or '?'} [{dev.address}]...", file=sys.stderr, flush=True)
    stop_evt = asyncio.Event()

    def on_disconnect(_client):
        print("\n[BLE disconnected]", file=sys.stderr, flush=True)
        stop_evt.set()

    def on_notify(_sender, data: bytearray):
        sys.stdout.write(bytes(data).decode("utf-8", errors="replace"))
        sys.stdout.flush()

    async with BleakClient(dev, disconnected_callback=on_disconnect, timeout=15.0) as client:
        print(f"Connected (MTU={client.mtu_size}). Subscribing to NUS TX...", file=sys.stderr, flush=True)
        await client.start_notify(NUS_TX_UUID, on_notify)

        if args.send:
            await asyncio.sleep(0.4)
            for cmd in args.send:
                await send_line(client, cmd)
                await asyncio.sleep(0.25)

        pump_task = None
        if not args.no_stdin and sys.stdin.isatty():
            pump_task = asyncio.create_task(stdin_pump(client, stop_evt))

        if args.duration > 0:
            try:
                await asyncio.wait_for(stop_evt.wait(), timeout=args.duration)
            except asyncio.TimeoutError:
                stop_evt.set()
        else:
            await stop_evt.wait()

        if pump_task is not None:
            pump_task.cancel()
        if client.is_connected:
            try:
                await client.stop_notify(NUS_TX_UUID)
            except Exception:
                pass
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="BLE NUS serial console for ESP32-C3 BIS player")
    parser.add_argument("--name", default="C3-BIS-Audio", help="Advertised BLE name substring")
    parser.add_argument("--address", default=None, help="Optional BLE address/UUID")
    parser.add_argument("--scan-timeout", type=float, default=12.0, help="Scan timeout seconds")
    parser.add_argument("--duration", type=float, default=0.0, help="Auto-disconnect after N seconds (0=forever)")
    parser.add_argument("--send", action="append", default=[], help="Command to send after subscribe (repeatable)")
    parser.add_argument("--no-stdin", action="store_true", help="Do not read interactive commands from stdin")
    parser.add_argument("--reconnect", action="store_true", help="Automatically reconnect after disconnect")
    args = parser.parse_args()
    try:
        if not args.reconnect:
            return asyncio.run(run(args))
        while True:
            rc = asyncio.run(run(args))
            if args.duration > 0:
                return rc
            print("Reconnecting in 1.5s...", file=sys.stderr, flush=True)
            import time
            time.sleep(1.5)
    except KeyboardInterrupt:
        return 0


if __name__ == "__main__":
    raise SystemExit(main())
