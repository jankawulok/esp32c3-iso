#!/usr/bin/env python3
"""End-to-end LE Audio test driving examples/auracast_speaker in esp-emu via --ble-hci."""

from __future__ import annotations

import argparse
import asyncio
import os
import shutil
import socket
import struct
import sys
from pathlib import Path

from bumble import att, controller, core, device, hci, host, link, pairing
from bumble.transport import tcp_server


UUID_DIS = core.UUID.from_16_bits(0x180A)
UUID_VCS = core.UUID.from_16_bits(0x1844)
UUID_BASS = core.UUID.from_16_bits(0x184F)
UUID_PACS = core.UUID.from_16_bits(0x1850)
UUID_CAS = core.UUID.from_16_bits(0x1853)
UUID_TMAS = core.UUID.from_16_bits(0x1855)

UUID_MODEL_NUM = core.UUID.from_16_bits(0x2A24)
UUID_FW_REV = core.UUID.from_16_bits(0x2A26)
UUID_MFR_NAME = core.UUID.from_16_bits(0x2A29)
UUID_TMAP_ROLE = core.UUID.from_16_bits(0x2B51)
UUID_VCS_STATE = core.UUID.from_16_bits(0x2B7D)
UUID_VCS_CONTROL = core.UUID.from_16_bits(0x2B7E)
UUID_BASS_CP = core.UUID.from_16_bits(0x2BC7)
UUID_BASS_RECV_STATE = core.UUID.from_16_bits(0x2BC8)
UUID_PACS_SNK = core.UUID.from_16_bits(0x2BC9)
UUID_PACS_SNK_LOC = core.UUID.from_16_bits(0x2BCA)
UUID_PACS_AVAIL_CTX = core.UUID.from_16_bits(0x2BCD)
UUID_PACS_SUPP_CTX = core.UUID.from_16_bits(0x2BCE)


async def run_test(esp_emu_bin: str, firmware: Path, elf: Path) -> None:
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(("127.0.0.1", 0))
    sock.listen(1)
    sock.setblocking(False)
    port = sock.getsockname()[1]

    hci_transport = await tcp_server.open_tcp_server_transport_with_socket(sock)
    ble_link = link.LocalLink()

    class DutController(controller.Controller):
        """Ensure LocalLink ACL routing uses this controller's active public LE address when RPA/static is unset."""

        def send_acl_data(self, *args, **kwargs):
            return super().send_acl_data(*args, **kwargs)

    dut_controller = DutController(
        "esp32c3",
        host_source=hci_transport.source,
        host_sink=hci_transport.sink,
        link=ble_link,
        public_address=hci.Address("24:0A:C4:00:00:03/P"),
    )
    dut_controller.random_address = dut_controller.public_address

    def _link_send_acl_data(sender, destination_address, transport, data):
        if transport == core.PhysicalTransport.LE:
            dest = ble_link.find_le_controller(destination_address)
            conn_obj = next(
                (c for c in sender.le_connections.values() if c.peer_address == destination_address),
                None,
            )
            src_addr = conn_obj.self_address if conn_obj is not None else sender.random_address
            if dest is not None:
                asyncio.get_running_loop().call_soon(
                    lambda: dest.on_link_acl_data(src_addr, transport, data)
                )
            return
        link.LocalLink.send_acl_data(ble_link, sender, destination_address, transport, data)

    ble_link.send_acl_data = _link_send_acl_data  # type: ignore[method-assign]
    phone_controller = controller.Controller(
        "phone",
        link=ble_link,
        public_address=hci.Address("F0:DE:BC:9A:78:56/P"),
    )

    phone_host = host.Host(phone_controller, phone_controller)
    phone_dev = device.Device(
        name="Virtual Android Phone",
        address=hci.Address("F0:DE:BC:9A:78:56/P"),
        host=phone_host,
    )
    phone_dev.pairing_config_factory = lambda _conn: pairing.PairingConfig(
        sc=True,
        mitm=False,
        bonding=True,
        delegate=pairing.PairingDelegate(
            io_capability=pairing.PairingDelegate.IoCapability.NO_OUTPUT_NO_INPUT
        ),
    )

    uart_lines: list[str] = []
    bass_bis_event = asyncio.Event()

    cmd = [
        esp_emu_bin,
        "--chip",
        "esp32c3",
        "--firmware",
        str(firmware),
        "--elf",
        str(elf),
        "--ble-hci",
        f"tcp:127.0.0.1:{port}",
        "--timeout",
        "30s",
    ]
    proc = await asyncio.create_subprocess_exec(
        *cmd,
        stdout=asyncio.subprocess.PIPE,
        stderr=asyncio.subprocess.STDOUT,
    )

    async def pump_uart() -> None:
        assert proc.stdout is not None
        while True:
            raw = await proc.stdout.readline()
            if not raw:
                break
            line = raw.decode("utf-8", errors="replace").rstrip("\r\n")
            uart_lines.append(line)
            if "Starting BASS-targeted BIS" in line:
                bass_bis_event.set()

    pump_task = asyncio.create_task(pump_uart())

    try:
        await phone_dev.power_on()

        adv_found = asyncio.Future()

        def on_advertisement(adv):
            ad = adv.data
            name = ad.get(core.AdvertisingData.COMPLETE_LOCAL_NAME)
            if name == "ESP32-C3 Auracast" and not adv_found.done():
                adv_found.set_result(adv)

        phone_dev.on("advertisement", on_advertisement)
        await phone_dev.start_scanning(legacy=False, active=True)
        adv = await asyncio.wait_for(adv_found, timeout=15.0)
        await phone_dev.stop_scanning()

        appearance_raw = adv.data.get(core.AdvertisingData.APPEARANCE, raw=True)
        assert appearance_raw == b"\x41\x08", f"unexpected appearance: {appearance_raw!r}"
        uuids = adv.data.get(core.AdvertisingData.INCOMPLETE_LIST_OF_16_BIT_SERVICE_CLASS_UUIDS)
        for expected_uuid in (UUID_CAS, UUID_BASS, UUID_PACS, UUID_VCS, UUID_TMAS):
            assert expected_uuid in uuids, f"missing {expected_uuid} in adv UUIDs: {uuids}"
        print("[PASS] Step 1: Scanned Extended Advertising PDU from ESP32-C3 Auracast")

        conn = await phone_dev.connect(adv.address, own_address_type=hci.OwnAddressType.PUBLIC)
        disconnected = asyncio.Event()
        conn.on("disconnection", lambda _reason: disconnected.set())

        await asyncio.wait_for(conn.pair(), timeout=10.0)
        assert conn.is_encrypted, "link did not become encrypted after SC Just-Works pairing"
        print("[PASS] Step 2: Connected and completed SC Just-Works pairing")

        peer = device.Peer(conn)
        mtu = await peer.request_mtu(256)
        assert mtu >= 64, f"unexpected negotiated ATT MTU: {mtu}"
        await peer.discover_services()
        svcs_by_uuid = {s.uuid: s for s in peer.services}
        for required in (UUID_DIS, UUID_CAS, UUID_TMAS, UUID_PACS, UUID_BASS, UUID_VCS):
            assert required in svcs_by_uuid, f"missing GATT service {required}"
        await peer.discover_characteristics()

        # Verify DIS
        mfr = (await peer.read_value(peer.get_characteristics_by_uuid(UUID_MFR_NAME)[0])).decode()
        model = (await peer.read_value(peer.get_characteristics_by_uuid(UUID_MODEL_NUM)[0])).decode()
        fw = (await peer.read_value(peer.get_characteristics_by_uuid(UUID_FW_REV)[0])).decode()
        assert mfr == "Espressif" and model == "ESP32-C3 Auracast" and fw == "c3_cis_re"

        # Verify TMAS
        tmas_role = struct.unpack("<H", await peer.read_value(peer.get_characteristics_by_uuid(UUID_TMAP_ROLE)[0]))[0]
        assert tmas_role == 0x0020, f"unexpected TMAS role: 0x{tmas_role:04x}"

        # Verify PACS
        pac = await peer.read_value(peer.get_characteristics_by_uuid(UUID_PACS_SNK)[0])
        loc = await peer.read_value(peer.get_characteristics_by_uuid(UUID_PACS_SNK_LOC)[0])
        avail = await peer.read_value(peer.get_characteristics_by_uuid(UUID_PACS_AVAIL_CTX)[0])
        supp = await peer.read_value(peer.get_characteristics_by_uuid(UUID_PACS_SUPP_CTX)[0])
        assert len(pac) == 31 and pac[0] == 1 and pac[1] == 0x06 and pac[9] == 0xB4
        assert loc == b"\x03\x00\x00\x00"
        assert avail == b"\x07\x00\x00\x00" and supp == b"\x07\x00\x00\x00"
        print("[PASS] Step 3: Verified DIS, CAS, TMAS (BMR), and PACS (16/24/32/48 kHz)")

        # Verify VCS Control Point + Notifications
        vcs_state_chr = peer.get_characteristics_by_uuid(UUID_VCS_STATE)[0]
        vcs_cp_chr = peer.get_characteristics_by_uuid(UUID_VCS_CONTROL)[0]
        vcs_notes: asyncio.Queue[bytes] = asyncio.Queue()
        await peer.subscribe(vcs_state_chr, vcs_notes.put_nowait)

        init_vcs = await peer.read_value(vcs_state_chr)
        assert init_vcs == bytes([192, 0, 0]), f"unexpected initial VCS state: {init_vcs.hex()}"

        await peer.write_value(vcs_cp_chr, bytes([0x04, 0x00, 128]), with_response=True)
        note1 = await asyncio.wait_for(vcs_notes.get(), timeout=5.0)
        assert note1 == bytes([128, 0, 1]), f"unexpected VCS set note: {note1.hex()}"

        await peer.write_value(vcs_cp_chr, bytes([0x06, 0x01]), with_response=True)
        note2 = await asyncio.wait_for(vcs_notes.get(), timeout=5.0)
        assert note2 == bytes([128, 1, 2]), f"unexpected VCS mute note: {note2.hex()}"

        stale_failed = False
        try:
            await peer.write_value(vcs_cp_chr, bytes([0x04, 0x00, 64]), with_response=True)
        except att.ATT_Error as err:
            stale_failed = err.error_code == 0x80
        assert stale_failed, "expected ATT 0x80 Invalid Change Counter on stale write"
        print("[PASS] Step 4: Verified VCS Set Absolute Volume, Mute, Notifications, and counter guard")

        # Verify BASS 2 Receive State slots + metadata echo + ACL BIS handoff
        bass_recv_chrs = peer.get_characteristics_by_uuid(UUID_BASS_RECV_STATE, svcs_by_uuid[UUID_BASS])
        bass_cp_chr = peer.get_characteristics_by_uuid(UUID_BASS_CP, svcs_by_uuid[UUID_BASS])[0]
        assert len(bass_recv_chrs) == 2, f"expected 2 BASS Receive State slots, got {len(bass_recv_chrs)}"

        bass_notes: asyncio.Queue[bytes] = asyncio.Queue()
        await peer.subscribe(bass_recv_chrs[0], bass_notes.put_nowait)

        add_source_cmd = bytes([
            0x02,                              # Opcode: Add Source
            0x01,                              # Random address
            0x11, 0x22, 0x33, 0x44, 0x55, 0x66,
            0x03,                              # SID = 3
            0x56, 0x34, 0x12,                  # Broadcast_ID = 0x123456 LE
            0x02,                              # PA_Sync = Synchronize without PAST
            0xE8, 0x03,                        # PA_Interval
            0x01,                              # Num_Subgroups = 1
            0x02, 0x00, 0x00, 0x00,            # BIS_Sync = BIS 2
            0x04, 0x03, 0x01, 0x04, 0x00,      # Metadata (len 4): Media context
        ])
        await peer.write_value(bass_cp_chr, add_source_cmd, with_response=True)
        bass_note = await asyncio.wait_for(bass_notes.get(), timeout=5.0)
        assert len(bass_note) == 24, f"unexpected BASS Receive State len {len(bass_note)}: {bass_note.hex()}"
        assert bass_note[0] == 1 and bass_note[8] == 3
        assert bass_note[9:12] == bytes([0x56, 0x34, 0x12])
        assert bass_note[19:24] == bytes([0x04, 0x03, 0x01, 0x04, 0x00])

        # Speaker gracefully disconnects ACL after 300 ms notification grace delay and starts BIS acquisition
        await asyncio.wait_for(disconnected.wait(), timeout=5.0)
        await asyncio.wait_for(bass_bis_event.wait(), timeout=5.0)
        print("[PASS] Step 5: Verified BASS Add Source (2 slots, metadata echo), graceful ACL release, and BIS start")
    except Exception:
        print("--- esp-emu UART tail ---", file=sys.stderr)
        for line in uart_lines[-40:]:
            print(line, file=sys.stderr)
        raise
    finally:
        if proc.returncode is None:
            proc.terminate()
            try:
                await asyncio.wait_for(proc.wait(), timeout=3.0)
            except asyncio.TimeoutError:
                proc.kill()
                await proc.wait()
        await pump_task
        await hci_transport.close()
        sock.close()


def main() -> int:
    parser = argparse.ArgumentParser(description="Test auracast_speaker in esp-emu over --ble-hci + Bumble")
    parser.add_argument("--firmware", required=True, type=Path, help="Merged esp32c3 firmware .bin")
    parser.add_argument("--elf", required=True, type=Path, help="Application .elf")
    parser.add_argument(
        "--esp-emu",
        default=shutil.which("esp-emu") or "/Users/jankawulok/.local/bin/esp-emu",
        help="Path to esp-emu binary",
    )
    args = parser.parse_args()
    if not os.path.exists(args.esp_emu):
        print(f"Error: esp-emu not found at {args.esp_emu}", file=sys.stderr)
        return 1

    asyncio.run(run_test(args.esp_emu, args.firmware, args.elf))
    print("All esp-emu --ble-hci LE Audio tests passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
