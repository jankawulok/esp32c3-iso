#!/usr/bin/env python3
"""Build/run task-side receiver checks using actual IDF public headers.
No controller or radio behavior is tested. Requires a configured playback build.
"""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

component = Path(__file__).resolve().parents[1] / "components/c3_cis_re"
root = Path(os.environ["IDF_PATH"])
p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--build", type=Path, default=component.parents[1] / "examples/bis_player/build")
p.add_argument("--sdk", help="macOS SDK path; otherwise SDKROOT or xcrun default")
args = p.parse_args()
if not (args.build / "config/sdkconfig.h").is_file():
    p.error("configure the build first: sdkconfig.h is required")
compiler = os.environ.get("CC", "/usr/bin/clang" if sys.platform == "darwin" else "cc")
flags = ["-std=c11", "-Wall", "-Wextra", "-Werror"]
if sys.platform == "darwin":
    sdk = args.sdk or os.environ.get("SDKROOT") or subprocess.check_output(
        ["xcrun", "--show-sdk-path"], text=True).strip()
    flags += ["-isysroot", sdk]
flags += ["-I" + str(root / "components/bt/common/tinycrypt/include"),
          "-I" + str(component / "include"),
          "-I" + str(root / "components/esp_common/include"),
          "-I" + str(args.build / "config")]
tiny=root/'components/bt/common/tinycrypt/src'
cases = {
    "encoded": ["tests/test_bis_encoded.c", "c3_bis_encoded.c", "c3_bis_dual.c", "c3_bis_sdu_queue.c",
        "c3_bis_sdu_view.c", "c3_bis_sequence.c", "c3_bis_timing.c"],
    "packet_router": ["tests/test_bis_packet_router.c", "c3_bis_packet_router.c", "c3_big_control.c",
        "c3_bis_pdu.c", "c3_big_control_watch.c", "c3_biginfo.c", "c3_bis_channel.c"],
    "radio_seven": ["tests/test_radio_seven.c", "c3_radio_jobs.c", "c3_radio_group.c"],
    "dual_bis": ["tests/test_bis_dual.c", "c3_bis_dual.c", "c3_bis_sdu_queue.c", "c3_bis_timing.c"],
    "base": ["tests/test_base.c", "c3_base.c"],
    "bis_timing": ["tests/test_bis_timing.c", "c3_bis_timing.c"],
    "bis_candidate": ["tests/test_bis_rx_candidate.c", "c3_bis_rx_candidate.c", "c3_base.c", "c3_biginfo.c"],
    "bis_profile": ["tests/test_bis_profile.c", "c3_bis_profile.c", "c3_bis_timing.c"],
    "radio_jobs": ["tests/test_radio_jobs.c", "c3_radio_jobs.c"],
    "bis_plan": ["tests/test_bis_plan.c", "c3_bis_plan.c", "c3_biginfo.c", "c3_bis_channel.c"],
    "bis_crypto": ["tests/test_bis_crypto.c", "c3_bis_crypto.c", "c3_biginfo.c",
                   str(tiny/'aes_encrypt.c'),str(tiny/'cmac_mode.c'),
                   str(tiny/'ccm_mode.c'),str(tiny/'utils.c')],
    "receiver_start": ["tests/test_receiver_start.c", "c3_bis_receiver_owner.c",
                       "c3_bis_receiver_service.c", "c3_bis_receiver.c",
                       "c3_bis_sdu_view.c", "c3_bis_sequence.c", "c3_broadcast_select.c"],
    "audio_ingress": ["tests/test_audio_ingress.c", "c3_bis_audio_ingress.c", "c3_bis_pdu.c"],
    "big_control": ["tests/test_big_control.c", "c3_big_control.c", "c3_bis_pdu.c",
                    "c3_biginfo.c", "c3_bis_channel.c", "c3_big_control_watch.c"],
    "bis_header": ["tests/test_bis_pdu.c", "c3_bis_pdu.c"],
    "delivery_sequence": ["tests/delivery_sequence.c", "c3_bis_sequence.c"],
    "supervision": ["tests/rx_supervision.c", "c3_bis_rx_policy.c", "c3_big_control_watch.c"],
    "receiver_dispatch": ["tests/test_bis_receiver.c", "c3_bis_receiver.c",
                          "c3_bis_sdu_view.c", "c3_bis_sequence.c", "c3_broadcast_select.c"],
}
with tempfile.TemporaryDirectory(prefix="c3-receiver-host-") as directory:
    for name, sources in cases.items():
        binary = str(Path(directory) / name)
        subprocess.run([compiler, *flags, *(["-DC3_CIS_RE_DUAL_BIS_RECOVERY=1"] if name=="radio_seven" else []), *(str(component / s) for s in sources),
                        "-o", binary], check=True)
        subprocess.run([binary], check=True)
        print(name + ": PASS", flush=True)
print("Receiver host gate: PASS (radio not tested)")
