# ACL lifecycle evidence (static and live)

Status: partial controller/archive call-path analysis, with connected event-start/frame/HUS timer/arbiter insertion observers passing a fresh 60-second test after logger-stack correction. The opt-in scheduler program-submission observer passed 60 seconds/nine reads with zero drops. Its raw time/duration/selector and frame-callback pointer match the LLD event-start record; artifacts are in `evidence/20260928_program_trace/`. Removal, programming ISR/RX dispatch, and complete chronological ordering remain unverified. No custom scheduler state was written.

## Evidence source

- ESP-IDF v6.1 C3 normal controller archive: `components/bt/controller/lib_esp32c3_family/esp32c3/libbtdm_app.a`.
- Archive symbol/disassembly analysis with ESP RISC-V binutils 15.2.0.
- Physical target: ESP32-C3 v0.4. Baseline advertises and has accepted a Debian MT7925 central; runtime details are in `findings.md`.

## Runtime correlation: ordinary ACL baseline

The run in `/root/debian_bt_logs/20260928T095916Z/` adds live endpoint evidence to the static path below:

- Debian's MT7925 captured LE Enhanced Connection Complete with **central-side** HCI handle `512`, role Central, interval `48.75 ms`, latency `0`, and supervision timeout `420 ms`. The C3's NimBLE host independently logged **peripheral-side** HCI handle `1`, interval `39 * 1.25 ms`, latency `0`, and timeout `42 * 10 ms`. The numeric handles differ because the two controllers own separate handle namespaces.
- The C3 probe sampled internal LLD slot `1`, validating the statically recovered peripheral mapping for this connection. Its event counter advanced from the early connection values through about `1420`; converted controller time and ESP timer time advanced together, with `dropped=0` in every captured record.
- HCI traffic includes ATT service discovery and nine read request/response pairs for value handle `0x0003` (`0xFFF1`). Returned counter values progress from `1` through `9`. The C3 reported the test ending with NimBLE reason `531` and resumed connectable advertising; the board was not reset during the connected interval.
- This demonstrates that ordinary ACL traffic remains operational end-to-end. It implies the stock controller scheduler and LLD continue to service the link. The separate short run below captures selected LLD callbacks, but still does **not** expose the internal ordering or arguments of `r_sch_arb_insert`, `r_sch_prog_push`, RX ISR dispatch, or event completion. Those parts of the required direct ACL lifecycle trace remain incomplete.

## Live callback trace: Debian MT7925 short run

The run in `/root/debian_bt_logs/20260928T103153Z/` used the fixed-ring wrappers in `c3_acl_trace.c`. The wrappers are linked only for the dedicated baseline configuration and forward to the original controller functions, preserving raw return values. The serial trace showed:

- `r_lld_con_evt_start_cbk_eco`: repeated calls with connection-environment address `0x3fc9da08`, raw selector `1`, and time/duration fields. Environment counter `+124` advanced by one per event after connection.
- `r_lld_con_frm_cbk`: raw argument tuples with second argument `1` and third-argument values `2`, `3`, and `0`; raw return values included `0` and `1`. These observations align with the static scheduler-program callback dispatch, but do not independently assign semantic meaning to each value.
- `r_lld_con_tx_prog`: raw first argument/link slot `1`; raw returns included `0` and `1`.
- No `r_lld_con_rx` record was visible in the captured serial output. RX callback chronology therefore remains UNKNOWN.

The fixed-ring frame record now also captures the live `r_ip_funcs_p+0x860`
target before forwarding statuses 0/1 to the stock `r_lld_con_frm_cbk`, and
prints it from the trace task. This is read-only callback-path instrumentation;
it does not alter the table or callback arguments. The source compiled with the
existing ESP-IDF 6.1 RISC-V build flags and `CONFIG_C3_CIS_RE_ACL_TRACE=1`
forced for that compile. It has **not** been flashed or observed on hardware.
The next ACL trace should compare this runtime pointer with the startup
snapshot and retain the raw statuses; static callback reachability alone does
not establish target contents or runtime target stability.

The initial low-volume run completed five reads; the later compact run below passed the full 60-second window. The task drains all four bounded rings each RTOS tick and emits the last raw record, a per-window count, and cumulative per-ring drops once per second. It delays one tick at 100 Hz. The trace currently covers selected LLD callback edges only; it does not trace `r_sch_arb_insert`, `r_sch_arb_remove`, `r_sch_prog_push`, scheduler programming ISR dispatch, or completion ordering. The initial logger failures and corrections are recorded in [findings.md](findings.md).

The high-volume trace-on run `/root/debian_bt_logs/20260928T104039Z/` reported zero drops before the failure, then ended with host LE Connection Timeout (`0x08`) and a C3 boot. Its reset source is unknown. The trace-off control `/root/debian_bt_logs/20260928T104537Z/` passed nine reads over 60 seconds. After changing to one-second batched summaries and adding startup reset-reason logging, the compact trace-on run `/root/debian_bt_logs/20260928T105433Z/` also passed nine reads over 60 seconds. It logged event-start/frame records at about 20/40 per second with zero reported trace-ring drops, and TX-program records during setup. C3 disconnected with reason `531` after the host requested disconnect, resumed advertising, and did not reboot. Excessive UART logging is LIKELY to have contributed to the earlier failure, but its exact cause remains UNKNOWN.

## Static lifecycle fragments

| Stage | Evidence | Result | Confidence / gap |
|---|---|---|---|
| Connection environment | `r_lld_con_start` indexes `lld_con_env[]` using `a0*4`, allocates/initializes an environment object; `r_lld_con_start_eco` passes its preserved first argument unchanged into `r_lld_con_start` and indexes the same table. | One internal LLD slot selects the connection environment. | CONFIRMED. See next row for the statically recovered peripheral HCI mapping. |
| Peripheral connection setup and handle publication | `lld_adv_end_ind_handler_hack` passes its local connection-index byte to `r_llc_start`; `r_llc_start` indexes `llc_env[]` by the same value and calls `r_lld_con_start_eco` with it; `r_lld_con_start_eco` passes it unchanged to `r_lld_con_start`, which indexes `lld_con_env[]`. The advertising handler also passes that value to `r_hci_ble_conhdl_register` and writes it as the 16-bit handle in the LE Enhanced Connection Complete payload sent through `r_hci_send_2_host`. | For the peripheral accept path, static call-chain evidence establishes HCI handle = LLD slot index (also LLC slot index). | CONFIRMED statically and validated for the first live peripheral connection: NimBLE reported HCI handle `1`, and the read-only probe used LLD slot `1`. Do not generalize beyond this path without evidence. See [controller_abi.md](controller_abi.md). |
| Callback fields | `r_lld_con_start` stores the function pointer from `r_ip_funcs_p + 840` at environment offset `+24` and the pointer from `+828` at `+32`. `ip_funcs.o` relocations map those slots to `r_lld_con_evt_start_cbk` and `r_lld_con_evt_canceled_cbk`. | The environment carries event-start and event-cancel callback pointers. | CONFIRMED stored pointer identities; invocation context and end/completion callback semantics UNKNOWN. |
| Event scheduling | `ble_con_funcs_reset` stores `r_lld_con_sched_hack` into the `r_ip_funcs_p` slot at byte offset `0x3a8` (relocated as `r_lld_con_sched`). The replacement indexes `lld_con_env[]` from `a0`, calculates an anchor candidate and fills raw fields at environment offsets `+4`, `+8`, and `+16`; it calls the `r_ip_funcs_p` slot at byte offset `0x6b0`, whose relocation in `ip_funcs.o` is `r_sch_arb_insert`, passing the environment pointer. The arbiter compares offsets `+4/+8` to current controller time adjusted by `rwip_prog_delay` and 1000 HUS, normalizing at 625 ticks per half-slot. | Controller initialization explicitly installs an internal function-pointer replacement for the normal LLD scheduler entry. The replacement submits the connection environment pointer to the scheduler arbiter; `+4`/`+8` are coarse/fine scheduled time fields. | CONFIRMED table store, call flow, and time-field meaning. `+16` remains unknown; no application extension contract. |
| Event counter update | `r_lld_con_evt_start_cbk` reads halfwords at object offsets `+124` and `+126`, adds them and stores a halfword at `+124`. The getter reads `+124`. | Counter state update occurs in the start callback path; update wraps modulo 65536. | CONFIRMED static behavior and live progression: probe advanced roughly two counts per 100 ms at the negotiated 48.75 ms interval. Field `+126` meaning and eventual wrap remain UNKNOWN. |
| Event programming producer | `r_lld_con_evt_start_cbk` builds a temporary record at `sp+16` from the connection object and calls `r_sch_prog_push` through IP slot `+0x6c8`. The raw record stores include callback pointer from IP slot `+856`, connection fields `+4`, `+8`, `+16`, `+22`, identifier byte `+142`, and constants/zero bytes. See the callsite-specific table in [scheduler_layout.md](scheduler_layout.md). | The normal connection event-start callback feeds the internal scheduler-programming queue. | CONFIRMED call and raw stores; descriptor field meanings and whether queue programming directly controls baseband are partly UNKNOWN. |
| Scheduler event start | `ble_base_funcs_reset` stores `r_sch_arb_event_start_isr_hack` at `r_ip_funcs_p + 0x6a8`; `ip_funcs.o` relocates that slot as `r_sch_arb_event_start_isr`. `r_rwip_timer_hus_handler` tail-dispatches through this slot after the HUS timer interrupt. On its due-event path, the hack pops the next arbiter object, reads callback pointer `+24`, stores the active object pointer at `sch_arb_env +8`, and invokes the non-null callback with the object pointer in `a0`. It then tail-dispatches through slot `+0x6b4`, relocated as `r_sch_arb_prog_timer`. `r_lld_con_start` stores `r_lld_con_evt_start_cbk` at `+24`; `r_lld_con_sched_hack` submits the same connection environment pointer to `r_sch_arb_insert`. | Timer interrupt → installed scheduler dispatcher → due-object callback → next arbiter timer programming is CONFIRMED statically, including the object pointer passed to the callback. | Static chain CONFIRMED and selected downstream LLD callbacks observed live for 60 seconds. Timer interrupt timing, RF-relative ordering, arbiter insertion and timer programming callbacks themselves remain untraced live. |
| Frame start/end processing | `r_lld_con_frm_isr_eco` checks an IP-table function at offset `+2012`, may call `r_lld_con_start_hook`, then calls `r_lld_con_frm_isr` with its three original arguments and finally tail-calls `ble_con_evt_status_update`. In `r_lld_con_frm_isr`, `a0` indexes `lld_con_env[]`; for a non-NULL entry it first calls the arbiter-remove slot (`+0x6b8`) with the environment pointer and `a1=1`. Several branches update environment/scheduler state, and its final dispatch is through the `r_lld_con_sched` slot (`+0x3a8`) with three arguments. | ECO wrapper surrounds the base frame-ISR path with a platform check/start hook and status update. The base frame ISR removes/updates scheduling and reaches the connection-scheduler dispatch. | CONFIRMED call/argument flow; meaning of the three final arguments, timing boundary, and exact scheduling semantics UNKNOWN. |
| Optional event-status callback | `ble_con_evt_cb_register` stores its incoming `a0` in the same local anchor loaded by `ble_con_evt_status_update`; that wrapper tail-calls a non-NULL pointer. `r_lld_con_frm_isr_eco` calls it after the base frame-ISR path with `(a0=connection slot, a1=0)`. | This is an existing per-connection event-status callback seam. It receives no packet pointer/length in the observed caller and executes on the frame-ISR call path. | CONFIRMED storage and observed args; callback ABI beyond these args, timing safety, and registration contract UNKNOWN. Not an ISO RX payload callback. |
| Connection stop/removal | `r_lld_con_stop_hack` indexes `lld_con_env[]` by `a0`; for its observed active-state branch and nonzero `a1`, it calls `r_sch_arb_remove` with the environment pointer and literal `a1=0`, then calls IP-table slot `+800` with `(connection index, 1, 22)`. The shown function has no evident deallocation call. | Stop removes the connection environment from the arbiter before a further controller dispatch. | CONFIRMED raw branch/call sequence; slot `+800`, state-byte semantics, ownership transfer, and eventual free are UNKNOWN. |
| Frame callback dispatch | `r_lld_con_frm_cbk` receives three arguments and routes the third through a five-entry local table for values 0..4. Status 0/1 loads `lw t1, 860(a5)` (`+860` **decimal** = `IP+0x35c`, `r_lld_con_frm_isr` = `0x400010d0`; NOT `IP+0x860` `r_sch_arb_insert_hook`), swapping original `a0/a1` and passing the status as `a2`, and returns its result directly. Status 2/3/4 dispatches through `+932/+960/+864` decimal (`+0x3a4/+0x3c0/+0x360`). The scheduler program ISR handlers statically call their queued callback with codes 2, 3, 4 and 0/1; values above 4 go to the platform logging/error path. | Scheduler programming calls the stored LLD frame callback with two queued words plus a status code; statuses 0/1 reach `IP+0x35c` (`r_lld_con_frm_isr`), while `IP+0x860` has zero ROM callers in `esp32c3_rev3_rom.elf`. | CONFIRMED raw argument routing and ROM target `0x400010d0` (`audit_scheduler_direct_calls.py` `audit_rom_frame_cbk_dispatch`); pointer layouts, return meaning, status meanings, and chronology relative to RF TX/RX remain UNKNOWN. |
| TX/RX ISR entries | `r_lld_con_tx_isr` and `r_lld_con_rx_isr` index `lld_con_env[]` by `a0*4`, check for a non-NULL entry, then dispatch through IP-table slots `+0x3d0` and `+0x38c` respectively. These relocate to `r_lld_con_tx_prog` and `r_lld_con_rx`. TX additionally calls slot `+0x3b8` (`r_lld_con_tx`) before tail-dispatching to `r_lld_con_tx_prog`. | ISR entry arguments are internal slot indices, and work is conditional on an active environment. The named TX/RX entry functions forward into controller table functions; disassembly does not establish packet-level callback behavior. | CONFIRMED for the observed dispatch only. ISR callback semantics and exact event ordering UNKNOWN. |

## Scheduler programming ISR handoff (static)

In `r_rwble_isr_hack`, four branches test internal pending masks and call the IP-table entries identified by `ip_funcs.o` relocations as `r_sch_prog_tx_isr` (`+0x6d4`), `r_sch_prog_rx_isr` (`+0x6cc`), `r_sch_prog_skip_isr` (`+0x6d0`), and `r_sch_prog_end_isr` (`+0x6c0`). The wrapper explicitly puts `255` in `a0` for each call, after acknowledging the corresponding mask through controller register offset `+24`. These are raw mask values and an observed argument; their semantics are unknown. The handlers reach the circular scheduler queue described in [scheduler_layout.md](scheduler_layout.md), where queued callbacks receive status values `2`, `3`, `4`, or `0/1` according to dispatch path.

`ble_base_funcs_reset` replaces the end entry with `r_sch_prog_end_isr_hack`, which invokes reset-try, end-handler, and event-timer-state-reset slots in that order. Static init stores also wire `r_bt_bb_isr_hack`, `r_rwble_isr_hack`, and `r_rwbtdm_isr_wrapper_hack` into internal interrupt/IP/platform tables. This identifies a controller-owned ISR path; it is not an application hook and is not safe to override based on these names or offsets.

**Status:** archive control flow is confirmed. Live time/counter progression and ACL/GATT stability are confirmed separately, but there is still no direct live scheduler-programming or ISR callback trace. Exact interrupt source, status polarity, hardware-record correspondence, timing relative to RF, and runtime callback ordering remain UNKNOWN.

## Live scheduler-program ISR callbacks — 2026-09-28

The controller archive has four relevant references in `ip_funcs.o`: end ISR at `+0x6c0`, RX ISR at `+0x6cc`, skip ISR at `+0x6d0`, and TX ISR at `+0x6d4`. The direct dispatcher argument is the literal `a0=255`. `arch_main.o:ble_base_funcs_reset` stores `r_sch_prog_end_isr_hack` at `r_ip_funcs_p+0x6c0`; the other three remain direct handler entries. Link-time `--wrap` redirects those references to pass-through wrappers. In the linked image, the initial read-only table words at `+0x6cc/+0x6d0/+0x6d4` resolve to `__wrap_r_sch_prog_rx_isr` (`0x40387eca`), `__wrap_r_sch_prog_skip_isr` (`0x40387f06`), and `__wrap_r_sch_prog_tx_isr` (`0x40387ee8`). The `ble_base_funcs_reset` store at `+0x6c0` resolves to `__wrap_r_sch_prog_end_isr_hack` (`0x40387f20`). Each wrapper calls its recovered stock target, preserves its raw return, and publishes only `a0` and return `a0` to its own fixed ring. It does not log or allocate in ISR context.

The flashed image (`components/c3_cis_re/baseline/build/c3_cis_baseline.bin`, SHA-256 `75966a71633059b92012997f9e067f6ec38b88bc70d43a92529c5b19c8244ed8`; ELF `a078a2efbf29b3331e639dce04e4fefbbc776668770a7e26e1414ba58774d2a8`) passed the Debian test `/root/debian_bt_logs/20260928T193933Z/`: 60 seconds connected and nine GATT reads, followed by the requested disconnect (C3 reason `531`). The C3 public HCI handle and internal LLD slot were both `1`; the event/time probe advanced throughout the ACL interval. The trace task reported 65 per-window RX summaries and 65 end summaries during the connected interval, commonly 21–22 calls in each one-second window, plus 10 windows with TX callbacks. It observed raw `a0=0xff`; representative raw returns were RX `0`, TX `1`, and end `0x3fc93864`. No skip callback appeared in this run. These are raw callback observations; return values and pending masks are not assigned semantic meanings.

All ten event/frame/TX/RX/HUS/arbiter/program/ISR drop counters stayed zero in the connected windows. Trace-task stack low-water was 1,120 bytes. The run had no captured assert, panic, or reset; advertising resumed after the host disconnect. Evidence is retained at [serial.log](evidence/20260928_program_isr_trace/serial.log). The trace summaries drain separate rings, so their print order is not a per-event chronology. These scheduler programming callbacks do not prove reception of a BLE payload or ISO packet. Cancellation ownership, exact RF timing, and per-program-event callback ordering remain unresolved. No scheduler state was modified and no custom activity was inserted.

The programming handlers and BLE packer call the accessor at `r_plf_funcs_p +188` with zero in `a0`, then index the returned area at 16-byte strides. `r_sch_prog_init` iterates 16 such slots and sets bits `3..5` of the halfword at slot offset `+0` to raw state value `3`; the ISR handlers extract that value as `(halfword >> 3) & 7`. This confirms common indexed storage and raw initialization/inspection behavior, but does not identify its memory type or state meanings. See [scheduler_layout.md](scheduler_layout.md).

## Hook-name assessment

- Archive bodies `r_lld_con_tx_hook`, `r_lld_con_rx_hook`, and `r_lld_con_evt_start_cbk_hook` are four-byte stubs (`li a0,0; ret`). Their names alone do not prove they are runtime-replaceable hooks.

## Rev3 ROM LLD TX-program and RX bodies (static)

The rev3 ROM ELF has jump-table stubs at `0x40001140` (`r_lld_con_tx_prog`) and `0x400010fc` (`r_lld_con_rx`); the bodies are at `0x4001ab9a` and `0x4001a214`. These are fixed controller routines, not app-level packet callbacks.

### `r_lld_con_tx_prog`

- `a0` is multiplied by four to index `lld_con_env[]`; the slot pointer is dereferenced without a visible NULL check in this body. It checks connection environment offsets `+48`, `+40`, `+36`, `+132`, `+130`, and `+146`.
- If `+48` is empty, it copies the pointer at `+40` to `+48`; for a non-null pointer, it reads the halfword at pointed-to `+6`, masks to 10 bits, and stores at environment `+130`.
- A branch tests environment flag halfword `+132` bit `0x10`, the selected pointer at `+48`, field `+130`, and the first word at the selected pointer. The exact queue/packet meanings are UNKNOWN.
- When environment byte `+146 == 2`, it forms an 8-bit record selector from `(+142 * 9) + ((+145+1)&1)`, obtains platform record base by calling `r_plf_funcs_p+188` with `a0=0x1400`, then indexes a 14-byte-stride record and reads its first halfword. If that halfword’s bit 15 is clear, it updates a subsequent record halfword by clearing bit `0x10` and setting it again (the net value is unchanged for that bit); other field/state meaning is UNKNOWN.
- If `+146 != 2`, a table callback at `r_ip_funcs_p+1936` is tail-dispatched with the original slot index in `a0`. The body’s no-op returns and branch gates are preserved in disassembly; no public status is inferred.

### `r_lld_con_rx`

- `a0` indexes the `lld_con_env[]` pointer table at four-byte stride. Separately, the body computes `a0*90`; later it calls the EMI offset translator with `0x400`, adds `a0*90 + 80`, and reads a halfword there. This is consistent with a per-connection 90-byte region, but its field meaning is UNKNOWN. The environment pointer is read, and halfword `+132` has bit `0x4` cleared before processing. It calls through IP slot `+676` with the index; zero returns immediately, while the remaining path treats its nonzero result as a status/metadata word without assigning a meaning.
- It obtains a 20-byte-stride EMI-mapped record using `r_plf_funcs_p+188` (relocated as `r_emi_get_mem_addr_by_offset`) with offset `a0=0x1000`; the base selector is `p_lld_env+216`. It reads halfwords at per-record `+2/+4` and branches on low bits from the first plus flag bits of the IP result. The EMI initializer allocates 200 bytes for register selector 3, matching ten 20-byte records arithmetically; the valid selector range and record semantics remain UNKNOWN.
- Observed follow-on dispatches include IP slots `+912` with `(a0=connection environment, a1=0)`, `+680` with no newly prepared arguments, `+924` with `(a0=slot index, a1=connection environment)`, and `+916` with the same `(index, environment)` pair. These are controller-owned calls, not external packet notifications.
- The function checks status bits, copies environment word `+80` to `+88` on one branch, updates environment byte `+143` and halfword `+132` on another, and later stores a selected hardware-record halfword into environment `+152`. Additional branches derive a byte-sized value from another halfword, apply a conditional adjustment of four, call IP `+916`, and clear a halfword in the per-record area on its zero-return branch.

**Boundary:** this confirms the normal ACL receive path consults controller metadata and mutates ACL environment/hardware records. It does not expose an independent packet pointer/length callback or prove access to arbitrary access addresses, CRC init, channel, or CIS timing. The per-record layout, status meanings, table callback identities not relocation-verified here, and exact RF chronology remain UNKNOWN. Do not repurpose these ACL-specific functions as a generic ISO receive path.

### `r_lld_con_tx` queue and coexistence flow

Rev3 ROM disassembly at `0x4001a394` gives further ACL-only evidence:

- Entry `a0` is an `lld_con_env[]` index. The body forms a selector from `env[+142] * 9 + env[+144]`, reads `rwip_coex_cfg`, and consults the 14-byte-stride EMI-mapped controller record area returned by `r_plf_funcs_p+188` (relocated as `r_emi_get_mem_addr_by_offset`, input byte offset `0x1400`) when `env[+146]` is nonzero. The EMI initializer allocates 1260 bytes for register selector 4, exactly 90 records at this stride; maximum index and field meanings remain UNKNOWN. The selected record’s halfword flags at offsets `+0/+2/+4` drive branches.
- One branch obtains the pending packet pointer from `env[+40]`, reads its halfword at packet-object `+4`, and passes that value to the function at `r_ip_funcs_p+208` (relocation `ip_funcs.o+0xd0` -> `r_ble_util_buf_acl_tx_free_in_isr`). This proves a controller-owned ACL TX buffer is released on that path. It is not a payload delivery callback.
- If the selected packet is late against a time/value read from its object offsets `+4/+6`, the function calls the list helper at `r_modules_funcs_p+64` with `a0=env+40`, conditionally clears `env+48`, calls IP slot `+208` with the selected packet’s halfword `+4`, then reaches the controller message path. The ordering is confirmed; exact lateness/queue semantics are not.
- The controller message helper at `r_modules_funcs_p+228` is relocation-confirmed as `r_ke_msg_send_basic`. Observed calls use `(a0=524, a1=(connection_index<<8)|1, a2=255)` and `(a0=526, same a1, a2=255)`. Message identifiers and parameter semantics remain UNKNOWN.
- When `env[+146]` reaches zero, the body calls module slot `+480`, relocation-confirmed as `r_bt_rma_get_ant_by_act`, with a raw record value, connection index, and two stack-byte output pointers; it then composes a halfword into the platform record area selected by `r_plf_funcs_p+188(a0=0x1000)` at offset `connection_id*90`. This documents a coexistence/antenna-related path, not a generic BLE event setup contract.
- The selector byte `env[+144]` is toggled modulo two and combined with `env[+142]*9` before looping back through the state/record check. Exact relationship between this loop, subevents, and RF transmissions is UNKNOWN.

**Boundary:** This routine manages the ACL controller’s pending packet queue, controller records, coexistence state, and internal messages. It does not establish that applications can provide a packet pointer or control arbitrary access address, CRC init, PHY, channel, or start time. The 9/14/90 strides are raw arithmetic observations only. No LL buffer, message, or scheduler function was called.

### `r_lld_con_tx_prog_new_packet` producer

The ROM jump stub is `0x40001b74`; the rev3 body is `0x4001a8e2`. This is the other side of the ACL TX path and clarifies where some controller records come from:

- `a0` is multiplied by four to index `lld_con_env[]`; incoming `a1` is saved and compared with literal 2 on one selection path. Its source-level meaning is UNKNOWN.
- The body reads ACL environment `+36` (selected packet-related pointer), `+48` (another selected pointer), `+130/+132` (halfword state), `+142` (activity identifier), `+145` (alternating index), and `+146` (byte counter/state). These values control whether it constructs or skips a programming entry.
- On the entry-construction path, it forms an index from `env[+142]*9 + env[+145]`, obtains the platform record base using `r_plf_funcs_p+188(a0=0x1400)`, and writes a halfword at selected record `+2` from packet/environment state and a halfword at `+4` from another selected value. A second alternate index can be examined by its record halfword bit 15; when clear, the routine sets bit `0x10` in that alternate halfword. It then advances `env[+145]` modulo two, calls the installed IP slot `+1932` (relocation `ip_funcs.o+0x78c` -> `r_lld_con_tx_prog_new_packet_coex`) with the environment pointer, and increments byte `+146`.
- Other paths use `env[+130]` and packet pointer `env[+48]` to update halfword `+6` of the selected packet object using its existing 10-bit field, branch/status bits, and a capped decrement. The exact packet fields and retransmission meaning are UNKNOWN.
- The body reaches `r_lld_con_tx_prog_new_packet_coex`, whose archive implementation reads `rwip_coex_cfg`, calls module slot `+480` (`r_bt_rma_get_ant_by_act`) using controller-record-derived inputs, and updates a different area returned by `r_plf_funcs_p+188(a0=0x1000)` at 90-byte stride. This is evidence of a separate antenna/coexistence record path; it does not define packet payload bytes or a generic scheduler API.

**Boundary:** This producer is tightly bound to the existing ACL environment, ACL packet objects, fixed controller record selectors, and coexistence handling. No application-owned packet pointer or standalone arbitrary BLE event descriptor is accepted by the evidence recovered here. Do not invoke this function or fabricate the ACL fields it expects.

### ACL data and LLCP packet enqueue wrappers

The archive's `r_ble_util_buf_rx_alloc` and ISR variant obtain a controller buffer object from an internal free-list path, read its halfword at `+4`, and pass that raw value to the EMI address translator. The resolved address is used for validation/logging; the wrapper returns the raw offset value. The buffer is controller-owned and selected from its existing pool, so this is not a generic application buffer-registration API.

Archive `lld_con.o` bodies `r_lld_con_data_tx` and `r_lld_con_llcp_tx` show how existing ACL packet objects enter the LLD path:

- Both acquire/release the OS critical section through `r_osi_funcs_p+20/+24`, select `lld_con_env[a0]`, set bit `0x8` in environment halfword `+132`, and call IP slot `+976` (relocation `ip_funcs.o+0x3d0` -> `r_lld_con_tx_prog`) on a non-NULL connection environment.
- `r_lld_con_data_tx` passes incoming `a1` to module slot `+68` with `a0=env+40`; the module relocation identifies `r_co_list_push_back`. The same routine later reads environment byte `+143` into its return value. If selected environment flags/credits and flow-control state allow, it consults IP slot `+612`, compares raw values derived from environment `+72/+100`, and calls additional LLD paths while draining/decrementing state at `+126`. Exact credit and queue semantics remain UNKNOWN.
- `r_lld_con_llcp_tx` stores incoming `a1` at environment `+36`, sets the same `+132` bit, and calls `r_lld_con_tx_prog`; it also reads byte `+143` on the normal path. Its NULL-environment branch returns literal 12. Input-object lifetime and return-code meanings are UNKNOWN.

These are internal producers for the ACL packet object consumed by the ROM TX programmer; they do not make arbitrary app buffers valid. `r_lld_con_data_tx` may enqueue an item whose format/lifetime the controller owns, while the LLCP path uses a separate single-pointer field at `+36`. No pointer shape, packet header layout, or app-safe send API has been recovered. Do not call these wrappers from the CIS component.

## HCI ACL data ingress to LLD TX callsite

`llc_hci.o:hci_acl_data_handler` provides a controller callsite into the raw LLD data path:

- Entry `a2` is shifted right by eight and used as the LLC/connection index; entry `a1` is preserved as the HCI ACL packet pointer. The handler reads the packet length from byte `+13` of a controller/platform accessor result and validates the supplied/encoded length against it.
- After connection-state and flow-control checks, the nonempty-data path loads IP-table slot `+200`, relocation-confirmed at `ip_funcs.o+0xc8` as `r_ble_util_buf_acl_tx_elt_get`, with a halfword from the host ACL packet at `+4`. It initializes fields in the returned controller packet object, then calls IP slot `+816`. The relocation at `ip_funcs.o+0x330` resolves `+816` to `r_lld_con_data_tx`; the arguments at this call are `a0=derived LLC index`, `a1=prepared packet object`.
- A callback pointer loaded from an internal global is conditionally called after the LLD function returns with `(a0=0, a1=allocator result, a2=the original length field)`. The global’s ownership and callback contract are UNKNOWN. A separate zero-length/flow-control path calls IP slot `+1596` with `(a0=index, a1=1)`.

This verifies that the HCI ACL ingress code, not application code, prepares the object format consumed by `r_lld_con_data_tx`. The allocator identity/packet layout and the relation between HCI transport state and LLD ownership remain incomplete. This path is evidence for normal ACL transport and does not expose an ISO SDU path.
- `r_lld_con_start_hook` is executable code, not a data slot: it calls through `r_plf_funcs_p + 240` and then conditionally clears a byte in the object passed via `a3`.
- `ble_con_funcs_reset` explicitly installs several `_hack` and ECO functions into controller function-table slots, including `r_lld_con_sched_hack` in the `r_lld_con_sched` slot. This is a controller-initialization patch mechanism for these replacements. It does not prove that exported symbols ending `_hook` are application-safe registration points.
- `ip_funcs.o` contains pointer-table relocations for several `_hook` functions, but no safe application-side registration or override path has been established. Do not replace these entries.

## Live ROM hook target during a C3 ACL connection

ESP-IDF v6.1, ESP32-C3 v0.4, trace image SHA-256
`cd38ab4a58ece92da594a3319a0479562dd956866365c1aa53dfcee2ea452792`.
The isolated `C3_SAMPLE_ACL_HOOK_TRACE` image advertised as `C3-ACL-Hook`;
a local macOS CoreBluetooth central connected on handle 1 for about ten
seconds. The fixed-ring wrapper sampled the live `r_ip_funcs_p+0x860` word
before each ROM frame-callback invocation.

Observed frames with `arg2=0` repeatedly had `hook=0x40001ce0` and the stock
`r_lld_con_frm_cbk` returned `a0=1`, for example:

```text
frame_cb n=4 last=(00005536,00000001,00000000) hook=40001ce0 ->00000001
frame_cb n=188 last=(000062dc,00000001,00000000) hook=40001ce0 ->00000001
```

An `arg2=2` frame had no hook sample and returned zero, consistent with the
audited ROM dispatch selecting a different path. Status 1 was not observed.
This confirms that, on this chip and image, the status-0 ROM callback dispatch
through the live `0x40001ce0` target completes and propagates return value 1.
The separate startup read still sees four zero bytes at that address. Therefore
“zero bytes means the target cannot execute” is **DISPROVEN** for this observed
path; why instruction execution and data reads differ is **UNKNOWN**. Do not
replace the slot. The exact behavior for status 1 remains unqualified.

The observer preserved callback arguments and return values but adds linker
wrappers. Its rings reported trace drops during the connection (54 frame, 46
HUS-timer, 5 programmer-RX, and one each for event, arbiter-insert and
program-end); no reset or assertion occurred in the captured 35-second
window. Counts are therefore lower bounds, while the displayed last-frame
records directly establish the target and result. The run did not publish any
custom scheduler table and does not qualify whole-scheduler takeover.

### Loss-resistant status count during a longer ACL connection

A follow-up diagnostic added atomic raw-status counters independent of the
eight-record frame ring, then held a CoreBluetooth ACL connection for 30
seconds. The flashed image SHA-256 was
`1a8745f1398988091fc43560a8edf5009b8fae84b3b35210c2f5bfaf43b3e84f`.
The app reported 2,462 callbacks with raw `arg2=0`, zero with raw `arg2=1`,
and 2,479 with other raw values. The frame ring dropped 210 records, but this
does not affect the independent status counters. Status 1 therefore remains
**unobserved during this peripheral ACL scenario**; this finite run does not
establish that the ROM's status-1 branch is unreachable in other roles or
controller procedures. No crash, reset, or assert occurred. The C3 still runs
the silent `C3-ACL-Hook` diagnostic image.

### Identical route-table copy during a live ACL

The diagnostic `C3_SAMPLE_SCHED_ACL_TABLE_COPY` copies the complete 633-word
route image into static internal RAM after a successful ACL connection. It
briefly masks local interrupts for the aligned route-pointer store, leaves the
byte-identical copy published for 1.5 seconds, then briefly masks interrupts
again to restore the stock pointer. Every function target remains unchanged.
The frame observer records the table base and hook target it samples before
forwarding to the stock ROM callback.

ESP-IDF v6.1, C3 v0.4, app SHA-256
`2b558027d3ce41c21b72efbd6fe2529611dac517d22f53c076b5dd37c3f03e13`, ELF
SHA-256 `dee662cc01b1dd15f19b7f5cc36be6f18d6824ac05fc0572a94f8ab2342ec670`.
The CoreBluetooth central connected on handle 1. The task logged
`published=1`, then a live status-0 callback sampled copy base `0x3fc97f24`,
hook `0x40001ce0`, and raw return `1`. It subsequently reported
`stable=1 restored=1`; later callbacks sampled the original table at
`0x3fc9f524`. The link stayed active until the central disconnected it (raw
NimBLE reason 531). No crash, assert, or reboot occurred. The fixed trace rings
still overflowed (116 frame and 116 HUS-timer records in the later window),
but the loss-resistant callback counters and sampled copy base remained
available.

This confirms that a byte-identical route table can be published briefly
during this live peripheral ACL scenario and that the observed ROM callback
path sees the copied table. It does not test a changed route, concurrent
producers writing the route table, changed callbacks, scheduler ownership,
timer handoff, sleep/coexistence transitions, or safe retirement. It does not
qualify full scheduler takeover.

### One live ACL route changed to the ROM target and restored

The first forwarding-route probe correctly refused to publish: because the
example links `--wrap=r_sch_arb_insert`, the captured runtime table already
held the IRAM observer at IP+0x6b0 (`0x40381fb6`), rather than the assumed
ROM value. That attempt made no table change. The follow-up explicitly checks
the observed wrapper address and the separately resolved `__real` ROM thunk
(`0x40001500`). It copies the captured table, changes only IP+0x6b0 to the ROM
thunk, publishes the copy, waits 1.5 seconds, then restores the stock pointer.

ESP-IDF v6.1, C3 v0.4. A CoreBluetooth central connected on handle 1. The C3
reported `ACL insert-bypass published=1` with route
`0x40381fb6 -> 0x40001500`; a live status-0 callback sampled the copy base
`0x3fc97f24`. It then reported `stable=1 restored=1`, and subsequent callbacks
sampled the original base `0x3fc9f524`. ACL frame callbacks continued through
the 1.5-second interval; the central later disconnected normally (raw NimBLE
reason 531). No assert, reboot, or reset appeared. The image used for this
run had app SHA-256
`3975a5b4d9a37c88013c1f02512596f22b6ae6f0f0d59f17cd9209ce62d19916` and ELF
SHA-256 `217cb6e3c4caf4f547065d511dd7963c9dc4133578fe92c195ce2d0d9537bf13`.

This is evidence for a bounded single-route table change in this ACL case,
not a replacement scheduler. The ROM insert function handled all insertions
while the observer route was bypassed. The test does not establish exclusion
of every controller producer, queue/timer ownership, changed-callback safety,
sleep/coexistence behavior, or safe teardown after arbitrary controller
state changes.

### Component-owned forwarder entry during a live ACL

The next diagnostic replaces the same IP+0x6b0 route in a copied table with
`c3_acl_trace_insert_forwarder`, a distinct IRAM component function. It counts
calls, forwards the raw candidate once to `__real_r_sch_arb_insert`, and
returns the ROM result unchanged. It does not edit the candidate or decide
whether the ROM admits it. The original table pointer is restored after
1.5 seconds.

ESP-IDF v6.1, C3 v0.4; app SHA-256
`4fee5191b1648c645a144e97d1c82433342bde00963941e570932948736e3c1c`, ELF
SHA-256 `9822de159b8ac75257950d4a9a55c2b7578ca6abcf01a2081b235c1f53bbe139`.
The central connected on handle 1. The route update logged
`0x40381fb6 -> 0x403820a4`, the custom-entry counter advanced by 133 during
the window, and the task reported `stable=1 restored=1`. The frame observer
sampled the copied table base during the change and the stock table base after
restoration. The ACL remained active until the central disconnected; no reset,
assert, or reboot occurred. The fixed trace ring dropped frame/HUS samples,
but the forwarder call counter and table-base observations were independent of
those rings.

This confirms a component function can be installed as one live ACL scheduler
route and forward real insert requests to the ROM target in this scenario.
It does not show independent admission, queue ownership, conflict resolution,
timer scheduling, programmer control, or operation during coexistence/sleep.
The custom scheduler is still not replacing the native scheduler.

## Runtime trace still required

Deliverable 2 remains partial. The Debian MT7925 provides a working central; read-only HUS timer and arbiter insertion observers plus selected LLD callbacks passed a 60-second ACL/GATT run after increasing the probe logger stack to 2048 bytes. The run completed nine GATT reads, kept handle/link ID `1`, observed advancing controller event/time, and had zero probe or event/frame/TX/RX/HUS/arbiter-insert ring drops. The logger reported 1328 free stack bytes after 50 records. Live arbiter insertion samples confirmed the recurring ACL object's raw timing, duration, option/priority values, callback addresses, and unchanged fields across insertion. Static disassembly establishes timer-to-arbiter dispatch wiring. A complete directly observed lifecycle still needs removal, scheduler programming ISR, RX dispatch, and event completion ordering in a correlated capture. No scheduler state has been modified; custom insertion remains gated on Phase 5 ABI/ownership work.

### Live ACL empty-arbiter replay

With ESP-IDF v6.1 (`fff9895c82d`) on C3 v0.4, the ACL diagnostic reused the
bounded advertising insertion capture and replayed the receipts after restoring
the original route table. App SHA-256:
`6f1503defa1853e6786c695a728cc989f163ab77f66a2b1a7a08b97676b8ee80`.

CONFIRMED: 133 calls reached the forwarder, publication and restoration
passed, and the first eight samples matched on admission and coarse start
time. The fixed capture limit omitted 125 calls. All eight captures started
with empty arbiter roots and showed successful native publication.

UNKNOWN: fine placement, native refusal, conflict and victim handling.
The next capture must include nonempty roots and preserve enough evidence
to identify a displaced event before any cancellation callback can reinsert it.

The follow-up compared the full coarse/fine start and counted occupied root
observations across the entire window, independently of the eight-record
capture cap. ESP-IDF v6.1 (`fff9895c82d`), C3 v0.4, app SHA-256
`03afdb2dbfeaeeb7c9cba27e81738a714c9eff15a326ef2bb72d869407d10c45`.
CONFIRMED: eight matches, zero mismatches, and zero occupied-root samples
across 133 calls. The route restored successfully.
UNKNOWN: conflict and victim handling. The next experiment needs a second
controller activity while the ACL is active and must confirm overlapping
reservation geometry before counting a conflict.

### ACL with concurrent passive scanning

The diagnostic starts a 2.5-second stock NimBLE passive scan on connection
with a 60 ms interval and a 30 ms window. ESP-IDF v6.1 (`fff9895c82d`),
C3 v0.4, app SHA-256
`2d286237d13de2484b1ebba632449f984aee54fe3c5dd412f7d57b719c39cf7d`.

CONFIRMED: scan start returned zero, all 244 forwarder calls observed
nonempty arbiter roots, and route restoration passed. The replay correctly
skipped all eight retained samples because it supports only empty roots.
The other 236 calls exceeded the fixed capture cap.

UNKNOWN: which root was occupied and whether its reservation overlapped
the candidate. Capture the root roles and pending/active timing before
comparing a conflict decision. Occupancy alone is not a conflict receipt.

The follow-up copies the pending head and dispatched node prefixes with
local interrupts masked, and compares timing in the task after restoration.
ESP-IDF v6.1 (`fff9895c82d`), C3 v0.4, app SHA-256
`ea3ac7eb7652c5b83065d129b24e8aa2d397c07775cf627ef997dcdce972096e`.
CONFIRMED: 245 calls, stable publication and restoration, and overlaps
with the dispatched reservation in three of five comparable pairs.
None of the three comparable pending heads overlapped. These counts cover
candidate geometry at entry. UNKNOWN: adjusted geometry, decision parity,
and any displaced entries further down the pending list. Capture post-call
publication and a complete bounded pending list before replaying decisions.

A subsequent capture walked up to four pending nodes before insertion and
checked for candidate membership after ROM returned. Replay required complete
input roots, successful return and positive publication. ESP-IDF v6.1
(`fff9895c82d`), C3 v0.4, app SHA-256
`8785b08a87f6fe7fe89efb751416441473afe1cf4f3df68064f05c3100e69115`.
CONFIRMED: eight of eight retained admissions matched ROM on admission and
coarse/fine placement, including three candidates whose initial timing
overlapped the dispatched reservation. Of 245 calls, 237 exceeded the capture
cap. The route restored, and ACL stayed up until central disconnect.
UNKNOWN: refusal and victim transfer parity. The comparison does not check
displacements or distinguish temporary displacement followed by reinsertion.

Refusal replay now requires raw return 1, a complete post-call pending walk
without the candidate, and a different dispatched pointer. Refusals are
counted separately from admission and placement. ESP-IDF v6.1
(`fff9895c82d`), C3 v0.4, app SHA-256
`61b341ca3601c08d0bda676794fc99a4726e2f34be83041187a6f5f66af44349`.
CONFIRMED: 244 calls, eight matching admissions, 236 uncaptured calls,
and successful route restoration. UNKNOWN: refusal parity, because none of
the retained samples qualified. Use separate capture capacity for refusal
candidates so routine admissions cannot fill it.

The follow-up reserves eight records each for return-zero and return-one
calls. A separate raw return-one counter covers the whole forwarding window.
ESP-IDF v6.1 (`fff9895c82d`), C3 v0.4, app SHA-256
`0523691883529d17adf3393afd75b72560ae8c7e44a0ce6116b71e9e2b6a4529`.
CONFIRMED: 245 calls, zero raw return-one results, eight matching retained
admissions and successful restoration. The other 237 calls exceeded the
retained admission capacity. UNKNOWN: refusal parity. A different workload
or a bounded controlled overlap is needed to exercise rejection.

The passive scan window was increased from 30 to 60 ms, matching its 60 ms
interval. ESP-IDF v6.1 (`fff9895c82d`), C3 v0.4, app SHA-256
`39110a9ec48dcecf0c736759edc150f7ed8682c682dc1a30f7ebcf3d99fbdd9e`.
CONFIRMED: 286 insert calls, zero raw refusals, eight matched admissions,
and four overlaps among six comparable dispatched reservations. The route
restored and ACL ended at central disconnect. No assertion or reset appeared.
UNKNOWN: refusal parity. The existing HUS fixture drives timer callbacks
without inserting arbiter objects. A controlled refusal fixture needs an
evidence-backed candidate, a known blocker, and verified removal before either
object's dispatch deadline.
