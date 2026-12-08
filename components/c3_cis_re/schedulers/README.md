# ESP32-C3 BLE Scheduler Backends

Each scheduler backend lives in its own subdirectory under `components/c3_cis_re/schedulers/`:

| Folder | Backend | Hardware Leveraged | Status & Footprint |
| --- | --- | --- | --- |
| [`common/`](common/) | Shared BIS slot, wrap, & metric helpers (`c3_iso_scheduler.c`, `c3_iso_sched_metrics.c`, `c3_iso_scheduler_probe.c`) | None (pure C geometry/metrics) | Shared across backends & host checks |
| [`stock_overlay/`](stock_overlay/) | Mode A (`c3_sched.c`) — stock ROM arbiter overlay | Stock RW-BLE ROM arbiter + timers | Default (`C3_CIS_RE_RT_SCHED=OFF`); requires ACL idle during BIS |
| [`rt_flat/`](rt_flat/) | Flat RT V3 (`c3_rt_sched.c`) — minimal concurrent ACL+BIS arbiter | Native `sch_arb_env`, 16-slot `sch_prog_env` HW FIFO, native HUS/HS timers, 12 replaced routes + retained slot guard | **Active concurrent ACL+BIS path** (`C3_CIS_RE_SCHED_V3=ON` / `-DC3_AURACAST_SCHED_V3=ON`), `1,652` lines (`7.3 KB` 16-root RT IRAM closure, `~205.8 KB` total DRAM in `auracast_speaker`) |
| [`global_mode_b/`](global_mode_b/) | Legacy Mode B (`c3_sched_*.c`, `c3_iso_arbiter_shadow.c`) | Replaces 38 ROM routes + 2 GPTimers + shadow calendar/bridge | **Isolated legacy reference** (`C3_CIS_RE_SCHED_ROUTE_HANDOFF=ON` / `-DC3_AURACAST_REPLACEMENT_SCHED=ON`), `~12.8K` lines (`43–57 KB` RT IRAM closure, `~302.8 KB` total DRAM — unproven under live BIS audio) |

> [!NOTE]
> `components/c3_cis_re/priv_include/c3_sched_rt.h` stays in top-level `priv_include/` because `c3_acl_timing.c` includes it across non-scheduler builds as well.
