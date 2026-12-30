#!/usr/bin/env python3
"""Build/run task-side receiver checks using actual IDF public headers.
No controller or radio behavior is tested. Requires a configured native playback build
with sdkconfig.h and compile_commands.json for the actual ISO header contract.
"""
import argparse
import json
import shlex
import os
from pathlib import Path
import subprocess
import sys
import tempfile

component = Path(__file__).resolve().parents[1] / "components/c3_cis_re"
root = Path(os.environ["IDF_PATH"])
subprocess.run([sys.executable, str(component.parents[1] / "tools/check_pcm_recovery.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/check_controller_audio_pair.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/check_sample_decode.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/tests/test_iso_api.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/tests/test_arbiter_rx_replay.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/tests/test_scheduler_routes.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/tests/test_scheduler_rt_closure.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/tests/test_scheduler_clock_bindings.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/check_handoff_policy.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/check_controller_poll.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/check_iso_api.py"),
                "--idf", str(root)], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/check_rx_admission.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/check_activity_guard.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/check_reacquire_policy.py")], check=True)
subprocess.run([sys.executable, str(component.parents[1] / "tools/check_controller_acl.py")], check=True)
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
          "-I" + str(component / "priv_include"),
          "-I" + str(component / "schedulers/common/include"),
          "-I" + str(component / "schedulers/common/priv_include"),
          "-I" + str(component / "schedulers/rt_flat/include"),
          "-I" + str(component / "schedulers/global_mode_b/include"),
          "-I" + str(component / "schedulers/global_mode_b/priv_include"),
          "-I" + str(root / "components/esp_common/include"),
          "-I" + str(args.build / "config")]
tiny=root/'components/bt/common/tinycrypt/src'
cases = {
    "i2s_rate_plan": ["tests/test_i2s_rate_plan.c", "c3_bis_i2s_rate_plan.c", "c3_bis_playout_model.c"],
    "playout_model": ["tests/test_playout_model.c", "c3_bis_playout_model.c"],
    "rate_center": ["tests/test_rate_center.c", "c3_bis_rate_center.c"],
    "i2s_fractional": ["tests/test_i2s_fractional.c", "c3_bis_i2s_fractional.c", "c3_bis_i2s_rate_plan.c"],
    "rate_feedback": ["tests/test_rate_feedback.c", "c3_bis_rate_feedback.c", "c3_bis_playout_model.c"],
    "pcm_tracking": ["tests/test_pcm_tracking.c", "c3_bis_pcm_tracking.c"],
    "acl_preflight": ["tests/test_acl_preflight.c", "c3_acl_protection.c", "c3_acl_timing.c", "c3_acl_epoch.c", "schedulers/common/c3_iso_scheduler.c"],
    "acl_lifecycle_epoch": ["tests/test_acl_lifecycle_epoch.c", "c3_acl_lifecycle_epoch_hooks.c", "c3_acl_epoch.c"],
    "acl_epoch": ["tests/test_acl_epoch.c", "c3_acl_epoch.c"],
    "acl_protection": ["tests/test_acl_protection.c", "c3_acl_protection.c", "c3_acl_timing.c", "c3_acl_epoch.c", "schedulers/common/c3_iso_scheduler.c"],
    "scheduler_protection": ["tests/test_scheduler_protect.c", "schedulers/common/c3_iso_scheduler.c"],
    "native_refusal": ["tests/test_native_refusal.c", "c3_native_reject.c", "schedulers/common/c3_iso_scheduler.c"],
    "iso_scheduler": ["tests/test_iso_scheduler.c", "schedulers/common/c3_iso_scheduler.c"],
    "native_conflict": ["tests/test_native_conflict.c", "schedulers/common/c3_iso_scheduler.c"],
    "sched_routes": ["tests/test_sched_routes.c", "schedulers/global_mode_b/c3_sched_routes.c"],
    "sched_alarm_service": ["tests/test_sched_alarm_service.c", "schedulers/global_mode_b/c3_sched_alarm_service.c", "schedulers/global_mode_b/c3_sched_alarm.c", "schedulers/global_mode_b/c3_sched_timer_owner.c"],
    "sched_alarm_native": ["tests/test_sched_alarm_native.c", "schedulers/global_mode_b/c3_sched_alarm_native.c"],
    "sched_program_observe": ["tests/test_sched_program_observe.c", "schedulers/global_mode_b/c3_sched_program_observe.c"],
    "sched_arb_native": ["tests/test_sched_arb_native.c", "schedulers/global_mode_b/c3_sched_arb_native.c", "schedulers/global_mode_b/c3_sched_bridge.c", "schedulers/global_mode_b/c3_sched_native_event.c", "schedulers/global_mode_b/c3_sched_events.c", "schedulers/common/c3_iso_scheduler.c", "schedulers/global_mode_b/c3_iso_arbiter_shadow.c"],
    "sched_retry": ["tests/test_sched_retry.c", "schedulers/global_mode_b/c3_sched_retry.c", "schedulers/global_mode_b/c3_sched_bridge.c", "schedulers/global_mode_b/c3_sched_native_event.c", "schedulers/global_mode_b/c3_sched_events.c", "schedulers/common/c3_iso_scheduler.c", "schedulers/global_mode_b/c3_iso_arbiter_shadow.c"],
    "sched_rt_timers": ["tests/test_sched_rt_timers.c", "schedulers/global_mode_b/c3_sched_rt_timers.c"],
    "sched_rt_clock": ["tests/test_sched_rt_clock.c", "schedulers/global_mode_b/c3_sched_rt_clock.c"],
    "sched_kick": ["tests/test_sched_kick.c", "schedulers/global_mode_b/c3_sched_kick.c"],
    "sched_entry": ["tests/test_sched_entry.c", "schedulers/global_mode_b/c3_sched_entry.c", "schedulers/global_mode_b/c3_sched_entry_native.c"],
    "sched_dispatch": ["tests/test_sched_dispatch.c", "schedulers/global_mode_b/c3_sched_runtime.c", "schedulers/global_mode_b/c3_sched_entry.c", "schedulers/global_mode_b/c3_sched_entry_delivery.c", "schedulers/global_mode_b/c3_sched_dispatch.c", "schedulers/global_mode_b/c3_sched_engine.c", "schedulers/global_mode_b/c3_sched_retry.c", "schedulers/global_mode_b/c3_sched_bridge.c", "schedulers/global_mode_b/c3_sched_native_event.c", "schedulers/global_mode_b/c3_sched_events.c", "schedulers/common/c3_iso_scheduler.c", "schedulers/global_mode_b/c3_iso_arbiter_shadow.c", "schedulers/global_mode_b/c3_sched_programmer.c", "schedulers/global_mode_b/c3_sched_program_observe.c", "schedulers/global_mode_b/c3_sched_alarm.c", "schedulers/global_mode_b/c3_sched_plan.c", "schedulers/global_mode_b/c3_sched_slice.c", "schedulers/global_mode_b/c3_sched_timer_owner.c", "schedulers/global_mode_b/c3_sched_timer_service.c", "schedulers/global_mode_b/c3_sched_timer_readback.c", "schedulers/global_mode_b/c3_sched_alarm_service.c"],
    "sched_program_capture": ["tests/test_sched_program_capture.c", "schedulers/global_mode_b/c3_sched_program_capture.c", "schedulers/global_mode_b/c3_sched_program_observe.c"],
    "sched_alarm_entry": ['tests/test_sched_alarm_entry.c', 'schedulers/global_mode_b/c3_sched_insert_native.c', 'schedulers/global_mode_b/c3_sched_insert_service.c', 'schedulers/global_mode_b/c3_sched_arb_native.c', 'schedulers/global_mode_b/c3_sched_remove_service.c', 'schedulers/global_mode_b/c3_sched_remove_native.c', 'schedulers/global_mode_b/c3_sched_program_finish.c', 'schedulers/global_mode_b/c3_sched_finish_native.c', 'schedulers/global_mode_b/c3_sched_publication.c', 'schedulers/global_mode_b/c3_sched_publication_native.c', 'schedulers/global_mode_b/c3_sched_callback_irq.c', 'schedulers/global_mode_b/c3_sched_engine_native.c', 'schedulers/global_mode_b/c3_sched_runtime.c', 'schedulers/global_mode_b/c3_sched_runtime_native.c', 'schedulers/global_mode_b/c3_sched_program_guard.c', 'schedulers/global_mode_b/c3_sched_aux_publication.c', 'schedulers/global_mode_b/c3_sched_aux_native.c', 'schedulers/global_mode_b/c3_sched_dispatch.c', 'schedulers/global_mode_b/c3_sched_program_capture.c', 'schedulers/global_mode_b/c3_sched_frame.c', 'schedulers/global_mode_b/c3_sched_frame_native.c', 'schedulers/global_mode_b/c3_sched_acl_source.c', 'c3_acl_timing.c', 'schedulers/global_mode_b/c3_sched_callback_owner.c', 'schedulers/global_mode_b/c3_sched_callback_native.c', 'schedulers/global_mode_b/c3_sched_engine.c', 'schedulers/global_mode_b/c3_sched_retry.c', 'schedulers/global_mode_b/c3_sched_bridge.c', 'schedulers/global_mode_b/c3_sched_native_event.c', 'schedulers/global_mode_b/c3_sched_events.c', 'schedulers/common/c3_iso_scheduler.c', 'schedulers/global_mode_b/c3_iso_arbiter_shadow.c', 'schedulers/global_mode_b/c3_sched_programmer.c', 'schedulers/global_mode_b/c3_sched_program_observe.c', 'schedulers/global_mode_b/c3_sched_alarm.c', 'schedulers/global_mode_b/c3_sched_plan.c', 'schedulers/global_mode_b/c3_sched_slice.c', 'schedulers/global_mode_b/c3_sched_timer_owner.c', 'schedulers/global_mode_b/c3_sched_timer_service.c', 'schedulers/global_mode_b/c3_sched_timer_readback.c', 'schedulers/global_mode_b/c3_sched_alarm_service.c', 'schedulers/global_mode_b/c3_sched_alarm_entry.c', 'schedulers/global_mode_b/c3_sched_alarm_entry_native.c'],
    "sched_plan_entry": ['tests/test_sched_plan_entry.c', 'schedulers/global_mode_b/c3_sched_plan_entry.c', 'schedulers/global_mode_b/c3_sched_plan_entry_native.c', 'schedulers/global_mode_b/c3_sched_plan.c', 'schedulers/global_mode_b/c3_sched_plan_native.c'],
    "sched_init_entry": ['tests/test_sched_init_entry.c', 'schedulers/global_mode_b/c3_sched_insert_native.c', 'schedulers/global_mode_b/c3_sched_insert_service.c', 'schedulers/global_mode_b/c3_sched_arb_native.c', 'schedulers/global_mode_b/c3_sched_remove_service.c', 'schedulers/global_mode_b/c3_sched_remove_native.c', 'schedulers/global_mode_b/c3_sched_program_finish.c', 'schedulers/global_mode_b/c3_sched_finish_native.c', 'schedulers/global_mode_b/c3_sched_publication.c', 'schedulers/global_mode_b/c3_sched_publication_native.c', 'schedulers/global_mode_b/c3_sched_callback_irq.c', 'schedulers/global_mode_b/c3_sched_engine_native.c', 'schedulers/global_mode_b/c3_sched_runtime.c', 'schedulers/global_mode_b/c3_sched_runtime_native.c', 'schedulers/global_mode_b/c3_sched_program_guard.c', 'schedulers/global_mode_b/c3_sched_aux_publication.c', 'schedulers/global_mode_b/c3_sched_aux_native.c', 'schedulers/global_mode_b/c3_sched_dispatch.c', 'schedulers/global_mode_b/c3_sched_program_capture.c', 'schedulers/global_mode_b/c3_sched_frame.c', 'schedulers/global_mode_b/c3_sched_frame_native.c', 'schedulers/global_mode_b/c3_sched_acl_source.c', 'c3_acl_timing.c', 'schedulers/global_mode_b/c3_sched_callback_owner.c', 'schedulers/global_mode_b/c3_sched_callback_native.c', 'schedulers/global_mode_b/c3_sched_engine.c', 'schedulers/global_mode_b/c3_sched_retry.c', 'schedulers/global_mode_b/c3_sched_bridge.c', 'schedulers/global_mode_b/c3_sched_native_event.c', 'schedulers/global_mode_b/c3_sched_events.c', 'schedulers/common/c3_iso_scheduler.c', 'schedulers/global_mode_b/c3_iso_arbiter_shadow.c', 'schedulers/global_mode_b/c3_sched_programmer.c', 'schedulers/global_mode_b/c3_sched_program_observe.c', 'schedulers/global_mode_b/c3_sched_alarm.c', 'schedulers/global_mode_b/c3_sched_plan.c', 'schedulers/global_mode_b/c3_sched_slice.c', 'schedulers/global_mode_b/c3_sched_timer_owner.c', 'schedulers/global_mode_b/c3_sched_timer_service.c', 'schedulers/global_mode_b/c3_sched_timer_readback.c', 'schedulers/global_mode_b/c3_sched_alarm_service.c', 'schedulers/global_mode_b/c3_sched_init_entry.c', 'schedulers/global_mode_b/c3_sched_init_entry_native.c'],
    "sched_entry_catalog": ["tests/test_sched_entry_catalog.c", "schedulers/global_mode_b/c3_sched_entry_catalog.c", "schedulers/global_mode_b/c3_sched_route_image.c"],
    "sched_route_bundle": ["tests/test_sched_route_bundle.c", "schedulers/global_mode_b/c3_sched_route_bundle.c", "schedulers/global_mode_b/c3_sched_entry_catalog.c", "schedulers/global_mode_b/c3_sched_route_image.c"],
    "sched_route_handoff": ["tests/test_sched_route_handoff.c", "schedulers/global_mode_b/c3_sched_route_handoff.c", "schedulers/global_mode_b/c3_sched_route_handoff_native.c", "schedulers/global_mode_b/c3_sched_route_bundle.c", "schedulers/global_mode_b/c3_sched_entry_catalog.c", "schedulers/global_mode_b/c3_sched_route_image.c"],
    "sched_owner": ["tests/test_sched_owner.c", "schedulers/global_mode_b/c3_sched_owner.c"],
    "sched_engine": ["tests/test_sched_engine.c", "schedulers/global_mode_b/c3_sched_insert_native.c", "schedulers/global_mode_b/c3_sched_insert_service.c", "schedulers/global_mode_b/c3_sched_arb_native.c", "schedulers/global_mode_b/c3_sched_remove_service.c", "schedulers/global_mode_b/c3_sched_remove_native.c", "schedulers/global_mode_b/c3_sched_program_finish.c", "schedulers/global_mode_b/c3_sched_finish_native.c", "schedulers/global_mode_b/c3_sched_publication.c", "schedulers/global_mode_b/c3_sched_publication_native.c", "schedulers/global_mode_b/c3_sched_callback_irq.c", "schedulers/global_mode_b/c3_sched_engine_native.c", "schedulers/global_mode_b/c3_sched_runtime.c", "schedulers/global_mode_b/c3_sched_runtime_native.c", "schedulers/global_mode_b/c3_sched_program_guard.c", "schedulers/global_mode_b/c3_sched_aux_publication.c", "schedulers/global_mode_b/c3_sched_aux_native.c", "schedulers/global_mode_b/c3_sched_dispatch.c", "schedulers/global_mode_b/c3_sched_program_capture.c", "schedulers/global_mode_b/c3_sched_frame.c", "schedulers/global_mode_b/c3_sched_frame_native.c", "schedulers/global_mode_b/c3_sched_acl_source.c", "c3_acl_timing.c", "schedulers/global_mode_b/c3_sched_callback_owner.c", "schedulers/global_mode_b/c3_sched_callback_native.c", "schedulers/global_mode_b/c3_sched_engine.c", "schedulers/global_mode_b/c3_sched_retry.c", "schedulers/global_mode_b/c3_sched_bridge.c", "schedulers/global_mode_b/c3_sched_native_event.c", "schedulers/global_mode_b/c3_sched_events.c", "schedulers/common/c3_iso_scheduler.c", "schedulers/global_mode_b/c3_iso_arbiter_shadow.c", "schedulers/global_mode_b/c3_sched_programmer.c", "schedulers/global_mode_b/c3_sched_program_observe.c", "schedulers/global_mode_b/c3_sched_alarm.c", "schedulers/global_mode_b/c3_sched_plan.c", "schedulers/global_mode_b/c3_sched_slice.c", "schedulers/global_mode_b/c3_sched_timer_owner.c", "schedulers/global_mode_b/c3_sched_timer_service.c", "schedulers/global_mode_b/c3_sched_timer_readback.c", "schedulers/global_mode_b/c3_sched_alarm_service.c"],
    "sched_slice_service": ["tests/test_sched_slice_service.c", "schedulers/global_mode_b/c3_sched_slice_entry_native.c", "schedulers/global_mode_b/c3_sched_slice_service.c", "schedulers/global_mode_b/c3_sched_slice_entry.c", "schedulers/global_mode_b/c3_sched_slice.c"],
    "sched_slice_entry": ["tests/test_sched_slice_entry.c", "schedulers/global_mode_b/c3_sched_slice_entry.c", "schedulers/global_mode_b/c3_sched_slice.c"],
    "sched_slice": ["tests/test_sched_slice.c", "schedulers/global_mode_b/c3_sched_slice.c"],
    "sched_route_image": ["tests/test_sched_route_image.c", "schedulers/global_mode_b/c3_sched_route_image.c"],
    "sched_acl_capture": ["tests/test_sched_acl_capture.c", "schedulers/global_mode_b/c3_sched_acl_capture.c", "c3_acl_timing.c"],
    "sched_acl_source": ["tests/test_sched_acl_source.c", "schedulers/global_mode_b/c3_sched_program_observe.c", "schedulers/global_mode_b/c3_sched_acl_source.c", "schedulers/global_mode_b/c3_sched_callback_native.c", "c3_acl_timing.c", "c3_program_re.c"],
    "sched_callback_native": ["tests/test_sched_callback_native.c", "schedulers/global_mode_b/c3_sched_callback_native.c", "schedulers/global_mode_b/c3_sched_callback_irq.c"],
    "sched_plan_native": ["tests/test_sched_plan_native.c", "schedulers/global_mode_b/c3_sched_plan_native.c", "schedulers/global_mode_b/c3_sched_plan.c"],
    "sched_plan": ["tests/test_sched_plan.c", "schedulers/global_mode_b/c3_sched_plan.c"],
    "sched_alarm": ["tests/test_sched_alarm.c", "schedulers/global_mode_b/c3_sched_alarm.c"],
    "sched_timer_native": ["tests/test_sched_timer_native.c", "schedulers/global_mode_b/c3_sched_timer_native.c"],
    "sched_timer_service": ["tests/test_sched_timer_service.c", "schedulers/global_mode_b/c3_sched_timer_service.c", "schedulers/global_mode_b/c3_sched_timer_readback.c", "schedulers/global_mode_b/c3_sched_timer_owner.c", "schedulers/global_mode_b/c3_sched_bridge.c", "schedulers/global_mode_b/c3_sched_native_event.c", "schedulers/global_mode_b/c3_sched_events.c", "schedulers/common/c3_iso_scheduler.c", "schedulers/global_mode_b/c3_iso_arbiter_shadow.c"],
    "sched_timer_readback": ["tests/test_sched_timer_readback.c", "schedulers/global_mode_b/c3_sched_timer_readback.c", "schedulers/global_mode_b/c3_sched_timer_owner.c"],
    "sched_timer_owner": ["tests/test_sched_timer_owner.c", "schedulers/global_mode_b/c3_sched_timer_owner.c"],
    "sched_native_event": ["tests/test_sched_native_event.c", "schedulers/global_mode_b/c3_sched_native_event.c"],
    "sched_programmer": ["tests/test_sched_programmer.c", "schedulers/global_mode_b/c3_sched_programmer.c", "schedulers/global_mode_b/c3_sched_program_observe.c", "schedulers/global_mode_b/c3_sched_events.c"],
    "sched_writeback": ["tests/test_sched_writeback.c", "schedulers/global_mode_b/c3_sched_writeback.c", "schedulers/global_mode_b/c3_sched_timer_owner.c", "schedulers/global_mode_b/c3_sched_bridge.c", "schedulers/global_mode_b/c3_sched_native_event.c", "schedulers/global_mode_b/c3_sched_events.c", "schedulers/common/c3_iso_scheduler.c", "schedulers/global_mode_b/c3_iso_arbiter_shadow.c"],
    "sched_native_admission": ["tests/test_sched_native_admission.c", "schedulers/global_mode_b/c3_sched_bridge.c", "schedulers/global_mode_b/c3_sched_native_event.c", "schedulers/global_mode_b/c3_sched_events.c", "schedulers/common/c3_iso_scheduler.c", "schedulers/global_mode_b/c3_iso_arbiter_shadow.c"],
    "sched_bridge": ["tests/test_sched_bridge.c", "schedulers/global_mode_b/c3_sched_bridge.c", "schedulers/global_mode_b/c3_sched_native_event.c", "schedulers/global_mode_b/c3_sched_events.c", "schedulers/common/c3_iso_scheduler.c", "schedulers/global_mode_b/c3_iso_arbiter_shadow.c"],
    "sched_events": ["tests/test_sched_events.c", "schedulers/global_mode_b/c3_sched_events.c"],
    "arbiter_shadow": ["tests/test_arbiter_shadow.c", "schedulers/global_mode_b/c3_iso_arbiter_shadow.c", "schedulers/common/c3_iso_scheduler.c"],
    "arbiter_dispatch": ["tests/test_arbiter_dispatch.c", "schedulers/global_mode_b/c3_iso_arbiter_shadow.c", "schedulers/common/c3_iso_scheduler.c"],
    "queue_retirement": ["tests/test_queue_retirement.c"],
    "et_identity": ["tests/test_et_identity.c"],
    "rx_backing_plan": ["tests/test_rx_backing_plan.c", "c3_rx_backing_plan.c"],
    "backing_observation": ["tests/test_backing_observation.c", "c3_backing_observation.c", "c3_coex_identity.c", "c3_rx_record_re.c", "c3_radio_jobs.c"],
    "acl_timing": ["tests/test_acl_timing.c", "c3_acl_timing.c"],
    "coex_calendar": ["tests/test_coex_calendar.c", "c3_coex_calendar.c", "c3_split_reservation.c"],
    "bis_isr_rearm": ["tests/test_bis_isr_rearm.c", "c3_bis_isr_rearm.c"],
    "hw_features": ["tests/test_hw_features.c", "c3_hw_debug.c", "c3_intr_priority.c", "c3_bis_clock.c"],
    "rmt_features": ["tests/test_rmt_features.c", "c3_rmt_sequencer.c", "c3_rmt_radio_prof.c", "c3_rmt_core.c", "c3_bis_plan.c", "c3_biginfo.c", "c3_bis_channel.c"],
    "rmt_watchdog": ["tests/test_rmt_watchdog.c", "c3_rmt_watchdog.c", "c3_rmt_core.c"],
    "cis_acl_cs": ["tests/test_cis_acl_cs.c", "c3_cis_acl_cs.c", "c3_bis_channel.c"],
    "rmt_copy_recovery": ["tests/test_rmt_copy_recovery.c", "c3_rmt_copy_recovery.c", "c3_rmt_sequencer.c", "c3_rmt_core.c", "c3_bis_isr_rearm.c", "c3_bis_plan.c", "c3_biginfo.c", "c3_bis_channel.c", "c3_acl_protection.c", "c3_acl_timing.c", "c3_acl_epoch.c", "schedulers/common/c3_iso_scheduler.c"],
    "rt_sched_v3": ["tests/test_rt_sched_v3.c", "schedulers/rt_flat/c3_rt_sched.c", "schedulers/common/c3_iso_scheduler.c"],
    "biginfo_acad": ["tests/test_biginfo_acad.c", "c3_biginfo.c", "c3_per_adv_biginfo.c"],
    "bis_tx_driver": ["tests/test_bis_tx_driver.c", "c3_bis_tx_driver.c", "c3_biginfo.c", "c3_bis_channel.c",
        "c3_native_iso_broadcaster.c", "c3_native_iso_cig.c", "c3_native_iso_cis.c",
        "c3_native_iso_relay.c", "c3_native_iso_contract.c", "c3_native_big_callbacks.c",
        "c3_bis_timing.c", "c3_bis_sequence.c", "c3_bis_receiver.c",
        "c3_bis_sdu_view.c", "c3_broadcast_select.c"],
    "cis_central": ["tests/test_cis_central.c", "c3_cis_central_driver.c", "c3_cis_llcp_central.c",
        "c3_cis_crypto.c", "c3_cis.c", "c3_bis_channel.c",
        "c3_native_iso_cig.c", "c3_native_iso_cis.c", "c3_native_iso_broadcaster.c",
        "c3_native_iso_relay.c", "c3_native_iso_contract.c", "c3_native_big_callbacks.c",
        "c3_bis_timing.c", "c3_bis_sequence.c", "c3_bis_receiver.c",
        "c3_bis_sdu_view.c", "c3_broadcast_select.c",
        str(tiny/'aes_encrypt.c'), str(tiny/'utils.c')],
    "mixed_stream_schedule": ["tests/test_mixed_stream_schedule.c", "c3_bis_plan.c", "c3_biginfo.c", "c3_bis_channel.c", "schedulers/common/c3_iso_scheduler.c", "c3_acl_protection.c", "c3_acl_timing.c", "c3_acl_epoch.c"],
    "split_reservation": ["tests/test_split_reservation.c", "c3_split_reservation.c"],
    "coex_identity": ["tests/test_coex_identity.c", "c3_coex_identity.c", "c3_radio_jobs.c", "c3_radio_group.c"],
    "rx_record_re": ["tests/test_rx_record_re.c", "c3_rx_record_re.c"],
    "rx_record_targets": ["tests/test_rx_record_targets.c", "c3_rx_record_re.c"],
    "handoff_idle": ["tests/test_handoff_idle.c", "c3_handoff_idle.c"],
    "bap_stream_binding": ["c3_bap_stream_api.c", "c3_bap_base_api.c", "tests/test_bap_stream_binding.c", "c3_bap_receiver.c", "../../examples/iso_receiver/main/bap_frontend.c", "c3_bap_stream_binding.c",
        "c3_bap_sink_state.c", "c3_bap_rx_contract.c", "c3_bis_profile.c", "c3_bis_timing.c",
        "c3_biginfo.c", "c3_native_iso_relay.c", "c3_native_iso_cis.c", "c3_native_iso_cig.c", "c3_native_iso_broadcaster.c", "c3_native_iso_contract.c", "c3_native_big_callbacks.c",
        "c3_bis_sequence.c", "c3_bis_receiver.c", "c3_bis_sdu_view.c", "c3_broadcast_select.c", "c3_base.c"],
    "bap_base_api": ["tests/test_bap_base_api.c", "c3_bap_base_api.c"],
    "bap_stream_tx_api": ["tests/test_bap_stream_tx_api.c", "c3_bap_stream_api.c",
        "c3_native_iso_broadcaster.c", "c3_native_iso_cig.c", "c3_native_iso_cis.c",
        "c3_native_iso_relay.c", "c3_native_iso_contract.c", "c3_native_big_callbacks.c",
        "c3_bis_timing.c", "c3_bis_sequence.c", "c3_bis_receiver.c",
        "c3_bis_sdu_view.c", "c3_broadcast_select.c"],
    "bap_sink_state": ["tests/test_bap_sink_state.c", "c3_bap_sink_state.c", "c3_bap_rx_contract.c", "c3_broadcast_select.c",
        "c3_bis_profile.c", "c3_bis_timing.c", "c3_biginfo.c"],
    "bap_rx_contract": ["tests/test_bap_rx_contract.c", "c3_bap_rx_contract.c"],
    "auracast_gatt_core": ["../../examples/auracast_speaker/tests/test_le_audio_gatt_core.c",
                           "c3_le_audio_gatt_core.c"],
    "le_audio_ascs": ["tests/test_le_audio_ascs.c", "c3_le_audio_ascs.c"],
    "bap_scan_delegator_api": ["tests/test_bap_scan_delegator_api.c", "c3_bap_scan_delegator_api.c",
                               "c3_le_audio_gatt_core.c"],
    "vcp_pacs_tmap_api": ["tests/test_vcp_pacs_tmap_api.c", "c3_vcp_vol_rend_api.c",
                          "c3_pacs_tmap_api.c", "c3_le_audio_gatt_core.c"],
    "auracast_speaker_control": ["../../examples/auracast_speaker/tests/test_speaker_control.c",
                                 "../../examples/auracast_speaker/main/speaker_control.c",
                                 "c3_le_audio_gatt_core.c", "c3_broadcast_select.c"],
    "auracast_speaker_mode_b": ["../../examples/auracast_speaker/tests/test_speaker_mode_b.c",
                                "../../examples/auracast_speaker/main/speaker_stream_pair.c",
                                "c3_biginfo.c", "c3_bis_crypto.c",
                                str(tiny / "aes_encrypt.c"),
                                str(tiny / "cmac_mode.c"),
                                str(tiny / "ccm_mode.c"),
                                str(tiny / "utils.c")],
    "native_relay_dual": ["tests/test_native_relay_dual.c", "c3_bap_rx_contract.c", "c3_native_iso_relay.c", "c3_native_iso_cis.c", "c3_native_iso_cig.c", "c3_native_iso_broadcaster.c", "c3_native_iso_contract.c",
        "c3_native_big_callbacks.c", "c3_bis_timing.c", "c3_bis_sequence.c", "c3_bis_receiver.c",
        "c3_bis_sdu_view.c", "c3_broadcast_select.c"],
    "native_relay": ["tests/test_native_relay.c", "c3_native_iso_relay.c", "c3_native_iso_cis.c", "c3_native_iso_cig.c", "c3_native_iso_broadcaster.c", "c3_native_iso_contract.c",
        "c3_native_big_callbacks.c", "c3_bis_timing.c", "c3_bis_sequence.c", "c3_bis_receiver.c",
        "c3_bis_sdu_view.c", "c3_broadcast_select.c"],
    "native_concurrent_bis": ["tests/test_native_concurrent_bis.c", "c3_native_concurrent_bis.c", "c3_native_iso_relay.c", "c3_native_iso_cis.c", "c3_native_iso_cig.c", "c3_native_iso_broadcaster.c", "c3_native_iso_contract.c",
        "c3_native_big_callbacks.c", "c3_bis_timing.c", "c3_bis_sequence.c", "c3_bis_receiver.c",
        "c3_bis_sdu_view.c", "c3_broadcast_select.c", "c3_bis_crypto.c", "c3_biginfo.c",
        str(tiny/'aes_encrypt.c'), str(tiny/'cmac_mode.c'), str(tiny/'ccm_mode.c'), str(tiny/'utils.c')],
    "native_iso_cis": ["tests/test_native_iso_cis.c", "c3_native_iso_cis.c", "c3_native_iso_cig.c", "c3_native_iso_broadcaster.c", "c3_native_iso_relay.c", "c3_native_iso_contract.c",
        "c3_native_big_callbacks.c", "c3_bis_timing.c", "c3_bis_sequence.c", "c3_bis_receiver.c",
        "c3_bis_sdu_view.c", "c3_broadcast_select.c"],
    "native_iso_broadcaster": ["tests/test_native_iso_broadcaster.c", "c3_native_iso_broadcaster.c", "c3_native_iso_cig.c", "c3_native_iso_cis.c", "c3_native_iso_relay.c", "c3_native_iso_contract.c",
        "c3_native_big_callbacks.c", "c3_bis_timing.c", "c3_bis_sequence.c", "c3_bis_receiver.c",
        "c3_bis_sdu_view.c", "c3_broadcast_select.c"],
    "native_iso_cig": ["tests/test_native_iso_cig.c", "c3_native_iso_cig.c", "c3_native_iso_broadcaster.c", "c3_native_iso_cis.c", "c3_native_iso_relay.c", "c3_native_iso_contract.c",
        "c3_native_big_callbacks.c", "c3_bis_timing.c", "c3_bis_sequence.c", "c3_bis_receiver.c",
        "c3_bis_sdu_view.c", "c3_broadcast_select.c"],
    "native_stream": ["tests/test_native_stream.c", "c3_native_receiver_stream.c",
        "c3_native_receiver_stream_config.c", "c3_bis_encoded.c", "c3_bis_dual.c", "c3_bis_sdu_queue.c",
        "c3_bis_sdu_view.c", "c3_bis_timing.c", "c3_bis_sequence.c", "c3_bis_rx_policy.c",
        "c3_big_control_watch.c", "c3_bis_receiver.c", "c3_broadcast_select.c"],
    "native_owner": ["tests/test_native_owner.c", "c3_native_receiver_owner.c",
        "c3_native_receiver_stream_config.c", "c3_bis_receiver_owner.c", "c3_bis_receiver_service.c",
        "c3_bis_receiver.c", "c3_bis_sdu_view.c", "c3_bis_sequence.c", "c3_broadcast_select.c"],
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
    "radio_group": ["tests/test_radio_group.c", "c3_radio_group.c", "c3_radio_jobs.c"],
    "radio_group_dual": ["tests/test_radio_group.c", "c3_radio_group.c", "c3_radio_jobs.c"],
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
    "i154_phy_mac": ["tests/test_i154_phy_mac.c", "c3_i154_phy.c", "c3_i154_mac.c"],
}
# Keep actual ISO/NimBLE/component types and build definitions. Substitute only
# host OS services; never copy controller/public ISO structures into fixtures.
manifest = args.build / "compile_commands.json"
if not manifest.is_file():
    p.error("configured native build compile_commands.json is required")
commands = json.loads(manifest.read_text())
subprocess.run([sys.executable, str(component.parents[1] / "tools/check_task_handoff_guard.py"),
                "--build", str(args.build.resolve())], check=True)
native = next((c for c in commands if Path(c["file"]).name == "c3_native_receiver_owner.c"), None)
if native is None:
    p.error("configure a native receiver build for the native-owner suite")
words = native.get("arguments") or shlex.split(native["command"])
includes = [w for w in words if w.startswith("-I") and
    "esp_libc/platform_include" not in w and "newlib/platform_include" not in w]
defines = [w for w in words if w.startswith("-D")]
# Lifecycle trace is checked separately with explicit controller/OS substitutes.
native_flags = [*flags, "-I" + str(component / "tests/host"), *includes, *defines,
    "-UNDEBUG", "-O1", "-ffunction-sections", "-fdata-sections",
    "-UC3_CIS_RE_CONTROLLER_POLL_PROBE", "-DC3_CIS_RE_CONTROLLER_POLL_PROBE=0",
    "-UC3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG", "-DC3_CIS_RE_HANDOFF_RETAIN_SCAN_CONFIG=0"]
# Unused inline wrappers in the real SDK headers reference unlinked transport
# services. Drop those sections; no transport stub or radio code is executed.
if sys.platform == "darwin":
    # NimBLE os/queue.h redefines the host BSD CIRCLEQ macros.
    native_flags += ["-Wno-macro-redefined", "-Wl,-dead_strip"]
else:
    native_flags += ["-Wl,--gc-sections"]
with tempfile.TemporaryDirectory(prefix="c3-receiver-host-") as directory:
    for name, sources in cases.items():
        binary = str(Path(directory) / name)
        extra = (["-I" + str(root / "components/bt/esp_ble_audio/include"),
                  "-I" + str(root / "components/bt/esp_ble_audio/api/include")]
                 if name in ("bap_rx_contract", "native_relay_dual", "bap_sink_state",
                             "bap_stream_binding", "bap_base_api", "bap_stream_tx_api",
                             "bap_scan_delegator_api", "vcp_pacs_tmap_api") else [])
        if name in ("bap_sink_state", "bap_stream_binding", "bap_base_api",
                    "bap_stream_tx_api", "bap_scan_delegator_api", "vcp_pacs_tmap_api"):
            extra += ["-I" + str(root / "components/bt/esp_ble_audio/host/common/include"),
                      "-DCONFIG_BT_BAP_BASS_MAX_SUBGROUPS=1"]
        if name in ("auracast_speaker_control", "auracast_speaker_mode_b"):
            extra += ["-I" + str(component.parents[1] / "examples/auracast_speaker/main")]
        if name == "rt_sched_v3":
            extra += ["-DC3_SCHED_AUDIT=1"]
        if name == "auracast_speaker_mode_b":
            extra += ["-DC3_BIS_CRYPTO_SW_AES=1"]
        use_native = name in ("native_owner", "native_stream", "native_relay",
                              "native_relay_dual", "native_concurrent_bis",
                              "native_iso_cis", "native_iso_broadcaster", "native_iso_cig",
                              "bis_tx_driver", "cis_central",
                              "bap_rx_contract", "bap_sink_state", "bap_stream_binding",
                              "bap_base_api", "bap_stream_tx_api",
                              "bap_scan_delegator_api", "vcp_pacs_tmap_api")
        if name in ("native_relay_dual", "native_concurrent_bis", "bap_stream_binding"):
            extra += ["-UC3_CIS_RE_DUAL_BIS_BACKEND", "-DC3_CIS_RE_DUAL_BIS_BACKEND=1"]
        if name == "native_concurrent_bis":
            extra += ["-DC3_BIS_CRYPTO_SW_AES=1"]
        if name == "cis_central":
            extra += ["-DC3_CIS_CRYPTO_SW_AES=1"]
        if name == "native_stream":
            extra += ["-UC3_CIS_RE_SPLIT_RESERVATIONS", "-DC3_CIS_RE_SPLIT_RESERVATIONS=1",
                      "-UC3_CIS_RE_SPLIT_CANCEL_COPIES", "-DC3_CIS_RE_SPLIT_CANCEL_COPIES=1"]
        if name == "bap_stream_binding":
            # Ownership must not be inferred from optional fallback silence policy.
            extra += ["-UC3_CIS_RE_RX_SILENCE_MS", "-DC3_CIS_RE_RX_SILENCE_MS=0",
                      "-DC3_ISO_RECEIVER_CHANNELS=1"]
        if name in ("radio_seven", "coex_identity", "radio_group_dual"):
            extra += ["-DC3_CIS_RE_DUAL_BIS_RECOVERY=1"]
        subprocess.run([compiler, *(native_flags if use_native else flags), *extra,
                        *(str(component / source) for source in sources),
                        "-o", binary], check=True)
        if name=="bap_stream_binding":
            for scenario in ["clean", "pending", "path_error", "bad_frame", "foreign",
                             "failed_sync", "mutation", "reuse", "single2", "freq32",
                             "handoff_release_fail", "handoff_refresh_fail", "frontend_bis2", "frontend", "frontend_reuse",
                             "frontend_wrong_source", "frontend_missing_ad", "frontend_wrong_handle", "frontend_loss"]:
                subprocess.run([binary, scenario], check=True)
            dual_binary = binary + "_frontend_dual"
            subprocess.run([compiler, *native_flags, *extra,
                            "-UC3_ISO_RECEIVER_CHANNELS", "-DC3_ISO_RECEIVER_CHANNELS=2",
                            *(str(component / source) for source in sources),
                            "-o", dual_binary], check=True)
            for scenario in ["frontend", "frontend_reuse", "frontend_wrong_source",
                             "frontend_missing_ad", "frontend_wrong_handle", "frontend_loss"]:
                subprocess.run([dual_binary, scenario], check=True)
        elif name=="native_stream":
            for scenario in ["clean", "reuse", "budget", "duplicate", "dual_tail", "cancel", "foreign", "worker_busy", "custom_acquire",
                "acquire", "profile", "router", "encoded", "output", "open", "run", "service",
                "route_error", "offer_error", "delivery_error", "pair_error", "finish", "cancel_error",
                "frozen_clock", "backpressure", "rejected"]:
                subprocess.run([binary, scenario], check=True)
        elif name=="native_owner":
            for scenario in ["admission", "isr", "clean", "controlled", "reason", "custom", "initialize",
                "prepare", "discovery", "stream", "unclean", "path", "detach", "application", "disable", "rearm"]:
                subprocess.run([binary, scenario], check=True)
        else:
            subprocess.run([binary], check=True)
        print(name + ": PASS", flush=True)
print("Receiver host gate: PASS (radio not tested)")
