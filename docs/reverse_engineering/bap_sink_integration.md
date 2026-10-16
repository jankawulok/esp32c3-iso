# Official BAP broadcast-sink integration audit

Date: 2026-10-15. Read-only SDK/source/archive inspection; no RF, flash or patches.
SDK: ESP-IDF v6.1 `fff9895c82d744c7237be8847347bdd1b07c6643`.
Paths below are relative to that SDK unless marked repository-local. The upstream
`master` example changes independently; this audit targets the pinned checkout.

## Result

**CONFIRMED:** implementing the public `esp_ble_iso_common_api.h` receiver subset
alone does not route stock BAP reception into this component. The audio wrapper
calls a prebuilt BAP implementation, which calls internal `bt_iso_*` entry points
and expects stock periodic-sync objects/listeners. A second independent problem
is the available H4 audio archive's single-float ABI versus the C3 soft-float build.
Neither finding establishes a C3 radio hardware limitation. Existing reception
continues to work; these are upper-host integration/packaging boundaries.

No firmware behavior or official API coverage changed during this investigation.

## Observed call chain

```text
example main.c
  esp_ble_audio_common_init
    bt_le_gap_app_cb_register / bt_le_gatt_app_cb_register
    bt_le_host_init
    bt_le_audio_init -> library layout/config/function checks + resource setup
  esp_ble_audio_bap_broadcast_sink_create(PA handle, broadcast ID)
    bt_le_per_adv_sync_find_safe -> stock synced-object pool lookup
    bt_bap_broadcast_sink_create_safe -> archive sink create
  esp_ble_audio_bap_broadcast_sink_sync(BAP BIS mask, streams, code)
    bt_bap_broadcast_sink_sync_safe -> archive sink sync
      bt_iso_big_sync(stock PA object, ISO parameters, BIG output)
  archive connected/receive/disconnected callbacks -> BAP stream callbacks
  esp_ble_audio_bap_broadcast_sink_stop
    bt_bap_broadcast_sink_stop_safe -> bt_iso_big_terminate
```

Evidence: `components/bt/esp_ble_audio/api/esp_ble_audio_common_api.c` and
`esp_ble_audio_bap_api.c` (broadcast sink section); `_safe` archive call relocations.
Audio init source: `esp_ble_audio/host/common/init.c:bt_le_audio_init` checks
structure sizes, configuration and function tables before allocating resources
and initializing the NimBLE audio adapter. It is not our public ISO common init.

### Direct internal ISO relocations (H4 archive)

Offsets are relative to named object text sections, not ROM addresses or layouts.

| Object / section | Relocation offset | Target |
| --- | --- | --- |
| `bap_broadcast_sink.c.o`, `.text.bt_bap_broadcast_sink_register_cb` | `0x4c` | `bt_iso_big_register_cb` |
| `bap_broadcast_sink.c.o`, `.text.bt_bap_broadcast_sink_sync` | `0x44a` | `bt_iso_big_sync` |
| `bap_broadcast_sink.c.o`, `.text.bt_bap_broadcast_sink_stop` | `0x1e` | `bt_iso_big_terminate` |
| `bap_iso.c.o`, `.text.bt_bap_setup_iso_data_path` | `0x7a` | `bt_iso_setup_data_path` |
| `bap_iso.c.o`, `.text.bt_bap_remove_iso_data_path` | `0x38` | `bt_iso_remove_data_path` |

`bap_stream.c.o` also references disconnect, send/send_ts and get_tx_sync internal
functions. Their presence in the object does not prove every sink execution path
uses them; dead-section reachability must be checked before adding dependencies.
The public ISO wrapper in `esp_ble_iso/api/esp_ble_iso_common_api.c` calls this
same internal host layer; stock BAP does not call that public wrapper in reverse.

## Exact integration gaps

| Boundary | Stock SDK evidence / requirement | Our component / required work |
| --- | --- | --- |
| Build configuration | `components/bt/Kconfig` gates Audio on `SOC_BLE_AUDIO_SUPPORTED`; BAP sink selects ISO receiver, which selects stock `BT_ISO`. Audio CMake links `${idf_target}/libble_audio.a`; supplied targets here are H4/S31. | C3 uses stock ISO disabled to avoid competing implementations. Need an isolated C3 build integration; do not enable stock ISO just to expose headers. |
| Archive ABI | H4 sink/ISO/stream objects: ELF32 RISC-V, RVC, single-float ABI (`e_flags=0x3`), ISA includes F. C3 main object: RVC, soft-float (`0x1`). | `ld -r` rejects their combination with “can't link single-float modules with soft-float modules”. Need compatible source rebuild or separately qualified object adaptation. This does not prove every selected object executes FP instructions. Do not blindly clear ELF flags or enable unsupported instructions. |
| ISO dispatch | Sink/ISO archive relocations target `bt_iso_*`. | Public `esp_ble_iso_*` implementations are bypassed. Need exact-signature internal adapters or a source-compatible BAP layer using our public API. Internal `int` errno results must be translated, not aliased to `esp_err_t`. |
| PA identity | `broadcast_sink_create` calls `bt_le_per_adv_sync_find_safe`, which searches synced entries of the stock pool (`esp_ble_iso/host/common/scan.c`). | Our PA handle publication is not a stock object. Need a verified object/provider lifecycle, with no casts from handles or guessed structures. |
| BASE/BIGInfo delivery | `esp_ble_iso/host/common/app/gap.c` creates the stock PA object before notifying the application and forwards reports to PA listeners. `scan.c:hci_le_biginfo_adv_report` calls each listener's `biginfo` method. Audio init function table provides PA callback registration/info/lookup. | `c3_native_gap.c` emits copied application events, not those stock listeners. Merely redirecting `esp_ble_audio_gap_app_post_event` would not initialize the required objects or notify BAP. |
| Scheduling task | Stock safe wrappers use the host lock; BAP callbacks can run on the stock host dispatch context. | Our acquisition, BIG request and fixed two-channel binding require the persistent receiver owner. Need bounded command/event marshaling and lifetime/error receipts; do not invoke owner-only operations from another task. |
| PA loss at handoff | Official example treats PA loss as broadcast-source loss and deletes/resets its sink. | `c3_bis_reacquire.c` intentionally terminates PA for exclusive BIS ownership. Need separate physical handoff vs logical source-loss semantics, or true concurrent PA/BIS support. Do not conceal genuine loss. |
| Data path | `bap_iso.c.o` builds codec-derived path parameters and calls internal setup/remove. | Current path admits HCI + transparent coding, zero codec-specific fields. Recover actual LC3/HCI path values and translate only semantically equivalent requests; do not bypass validation. |
| BIS masks | BAP public docs use `BIT(1)|BIT(2)` (=6); ISO header uses `BT_ISO_BIS_INDEX_BIT(x)=BIT(x-1)` (=3). | A BAP facade must validate/convert masks once. Existing official ISO requests correctly use3. No ISO API mask change is needed. Exact archive conversion flow is not fully recovered here. |
| Termination | Public API stop drives BAP callbacks/state before sink deletion. Example and library versions differ in deletion placement. | Our terminate is accepted first; disconnected/BIG-stopped arrives only after confirmed backend cleanup. Adapter must retain sink/streams until those callbacks and avoid deletion inside an earlier request. |
| Memory | Selected archive objects call `lib_calloc_debug` / `lib_free_debug`; init verifies runtime tables/layouts. | Need allocation call-path/timing audit. No evidence here that receive ISR allocates, but zero-allocation packet processing is not established for stock BAP. Fixed C3 radio pools remain unchanged. |
| Format | Pinned example advertises mono16/24kHz,10ms,40–60 bytes. | Current experimental paired profile is48kHz/100bytes per BIS. Change application capabilities/selection to match admitted formats before expecting stereo. Encryption/framing remain unsupported. |
| Assistant control | PACS/BASS scan-delegator registration is part of the example. | Upper-layer service work; maintaining an ACL during exclusive BIS playback is still unqualified. Start with autonomous unencrypted scanning, without an Assistant connection. |

## Safe implementation order

1. Establish a C3-compatible BAP implementation/build route. Compare a source
   rebuild/port with selective archive adaptation using evidence, not symbol names.
   Keep upstream public BAP headers as the intended application contract.
2. Build a host fixture with actual pinned BAP/ISO types: PA establishment ->
   BASE -> BIGInfo -> selected channels. Verify mask conversion, ordering and
   that codec/QoS requests match our admitted radio profile. No radio required.
3. Implement explicit PA/provider and task-dispatch boundaries. Decide the logical
   PA lifetime across radio handoff; verify lost-source/termination/retry ordering.
4. Bridge the five receiver internal ISO operations above only after exact
   signatures, path parameters and return semantics are established. Preserve
   unsupported TX/CIS rejection and confirmed-retirement ownership guards.
5. Compile an encoded-only official-style BAP sink, then test acquisition,
   reception, stop/delete/restart on hardware. Keep LC3/I2S as separate consumers.
6. Add BASS/Assistant behavior after ACL coexistence, not as a prerequisite for
   autonomous reception. Broader codec/encrypted/framed support remains separate.

**Next small experiment:** recover the selected BAP objects' connected/data-path
and PA callbacks, then compare porting the source-level BAP receiver subset with
retargeting the archive. No commitment to undocumented prototypes or layouts yet.
The library ABI mismatch is a demonstrated blocker to unchanged linking, not a
claim that either adaptation approach is impossible.

## Reproduction and evidence identifiers

Run from this repository with the pinned SDK and RISC-V tools on PATH:

```sh
python tools/audit_bap_boundary.py --idf "$IDF_PATH" > /tmp/bap-boundary.json
```

The tool extracts three objects into a temporary directory, reads ELF attributes
and direct call relocations, and prints SDK commit/archive/object hashes. It does
not change the SDK, load code, flash or modify the archive. Generated inventories
and disassembly stay outside Git. It is an inventory, not a compatibility test.

To reproduce the ABI rejection with an existing C3 player build:

```sh
riscv32-esp-elf-ar p "$IDF_PATH/components/bt/esp_ble_audio/lib/lib/esp32h4/libble_audio.a" \
  bap_broadcast_sink.c.o > /tmp/bap-broadcast-sink.o
riscv32-esp-elf-ld -r \
  examples/bis_player/build/esp-idf/main/CMakeFiles/__idf_main.dir/main.c.obj \
  /tmp/bap-broadcast-sink.o -o /tmp/bap-c3-abi-probe.o
```

Expected in the inspected checkout: link failure due to float ABI mismatch. This
is a host toolchain probe, not execution or a firmware build. No unsafe ABI flag
changes were attempted.

SHA256 identifiers:

- H4 audio archive: `af54a58f33d427fafe2019d25802a28a9260019a11dd5c187dd0f09864f5d33a`.
- Pinned BAP API wrapper: `e8c0c8d8695fd2096b05994bd5f0069867ea22f6e7cde654d09cc8f70b31e8ff`.
- Pinned sink example main: `0a2221067ea1d49018776a778dee24def9e8ac210cb0658f45a1fe68e969e7fb`.

Confidence: call targets, source lifecycle and ELF/link mismatch **CONFIRMED**;
small internal receiver bridge being sufficient **UNKNOWN**; compatible BAP port
being feasible **LIKELY** but not built; full H4 archive execution on C3 **UNKNOWN**.
No assert/crash occurred: nothing was executed on the device in this investigation.

## PA and default data-path follow-up, 2026-10-16

H4 archive disassembly narrows two earlier unknowns:

- `lib_broadcast_sink_init` loads function-table slot+280 and passes relocated
  `cb.4` to it. Counting function-pointer fields in the exact SDK
  `host/common/init.c:struct lib_ext_funcs` places `_pa_sync_cb_register` at
  index70 (280bytes for this32-bit build), followed by get_info/lookup_addr.
  The source initializer names those callbacks. No new function-pointer ABI
  declaration is introduced; indirect table offsets remain version-pinned.
- `pa_recv` compares the incoming PA object with the saved pointer and hands its
  `net_buf_simple` input to `lib_data_parse` with `pa_decode_base`. `biginfo_recv`
  likewise selects the saved object before updating sink state and notifying
  sink callbacks. `pa_synced_cb` calls scan-delegator PA-state update. These
  corroborate object/listener identity as a required boundary, not just a handle.
- `bt_bap_setup_iso_data_path` reads codec path_id and ctlr_transcode. With
  transcode false it zeroes the path record and uses coding format3, copying
  the path ID. The codec-specific fields are copied only in the transcode branch.
  The SDK codec macro defaults to HCI path and transcode false. Thus the default
  HCI/transparent path matches our admitted path; no validation relaxation is
  justified. Non-default/vendor/controller-transcode paths remain unsupported.
- `broadcast_sink_iso_connected` directly calls `bt_bap_setup_iso_data_path`
  at section offset0x64. `broadcast_sink_iso_recv` forwards the existing info,
  byte pointer and length to stream recv; no direct allocation call appears in
  that inspected section. Indirect logging callbacks exist, so this alone is
  not proof of an allocation-free or bounded whole receive call graph.

A compile-only C3 probe against actual SDK headers confirms the observed codec
field offsets(path0,transcode1,id12,cid14,vid16,data_len20,data24), path record
layout(pid0,format1,cid2,vid4,delay8,cc_len12,cc16), and HCI0/transparent3 constants.
It does not validate opaque endpoint/sink layouts or make the H4 ABI compatible.
The initial probe omitted the SDK compiler response file and failed in libc
headers; retaining `@toolchain/cflags` fixes toolchain/libc selection and passes.

Reproduce with an already configured player build:

```sh
python tools/check_bap_layout.py --idf "$IDF_PATH"
```

The tool compiles `tests/c3_bap_layout_probe.c` to temporary storage using the
existing native-owner compile manifest. It does not link it into firmware or
execute the archive. No production source, firmware configuration or device state
changed. A compatible source-level BAP receiver port remains the preferred route
to investigate first; selective archive retargeting remains an alternative with
unresolved ISA, complete call-graph, layout/table and allocation requirements.
The demonstrated float-ABI link failure remains in force.

## First source-level boundary implementation, 2026-10-16

Added optional `c3_bap_rx_contract` using actual SDK public codec/ISO types, with
no H4 archive or opaque object reconstruction. Its two pure functions select
BIS1/2 and convert mask conventions, and construct the evidenced default
HCI/non-transcoding path. NO_PREF selection is deterministic; explicit overcapacity
or unavailable/unsupported requests cannot silently select another channel.
Tests also verify rejected requests leave outputs unchanged.

The actual paired ISO relay host fixture now obtains both its sync mask and path
through these helpers before calling official ISO APIs. This exercises the
BAP6 -> ISO3 boundary, both connections and path operations, equal timestamps,
independent SDU sequences and deferred cleanup notifications with the real relay.
It does not execute BAP library code or implement its PA/listener/object layer.
Next concrete boundary: fixed source-level sink state holding a selected source,
BASE/BIGInfo and stable streams, with explicit physical-PA handoff vs source-loss
states; prepare its lifecycle contract before exposing any official BAP symbol.


## Source-level stream bridge, 2026-10-16

The opt-in source path now owns stable public codec/QoS/ISO channel storage and
forwards actual relay events to BAP stream callbacks. It uses no private BAP
endpoint/sink layout and links no H4 archive. Inspecting the H4 disconnected
callback supports disconnected-before-stopped ordering, including pending streams;
actual SDK stream-ops declarations give those field identities. The implementation
requires normal owner context and complete detach before release. The next gap is
live PA/acquisition routing and frontend sink creation/callback registration,
not a need to relax the transparent data-path restriction. See [adapter contract](../bap_source_adapter.md).
