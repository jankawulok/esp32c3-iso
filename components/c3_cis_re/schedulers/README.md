# ESP32-C3 BLE Scheduler Backends

Each scheduler backend lives in its own subdirectory under `components/c3_cis_re/schedulers/`:

| Folder | Backend | Hardware Leveraged | Status & Footprint |
| --- | --- | --- | --- |
| [`common/`](common/) | Shared BIS slot, wrap, & metric helpers (`c3_iso_scheduler.c`, `c3_iso_sched_metrics.c`, `c3_iso_scheduler_probe.c`) | None (pure C geometry/metrics) | Shared across backends & host checks |
| [`rt_flat/`](rt_flat/) | Flat RT (`c3_rt_sched.c`) — sole active concurrent ACL+BIS arbiter | Native `sch_arb_env`, 16-slot `sch_prog_env` HW FIFO, native HUS/HS timers, 12 replaced routes + retained slot guard | **Default & sole active scheduler** in `auracast_speaker` and `bis_player` (`C3_CIS_RE_RT_SCHED=ON`; V1 `stock_overlay/` and `C3_SCHED_V3` ifdefs removed). `~7.3 KB` RT IRAM closure, `~205.8 KB` total DRAM in `auracast_speaker`. |
| [`global_mode_b/`](global_mode_b/) | Legacy Mode B / V2 (`c3_sched_*.c`, `c3_iso_arbiter_shadow.c`) | Replaces 38 ROM routes + 2 GPTimers + shadow calendar/bridge | **Frozen reference implementation only** (`C3_CIS_RE_SCHED_ROUTE_HANDOFF=ON`, built by `examples/scheduler_baseline`). `~12.8K` lines, `43–57 KB` RT IRAM closure, `~302.8 KB` total DRAM. |

> [!NOTE]
> `components/c3_cis_re/priv_include/c3_sched_rt.h` stays in top-level `priv_include/` because `c3_acl_timing.c` includes it across non-scheduler builds as well.
