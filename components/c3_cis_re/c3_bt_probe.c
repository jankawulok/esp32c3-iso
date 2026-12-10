#if C3_CIS_RE_ACL_CONTROLLER_BIS
#include "c3_acl_controller_rx.h"
#endif
#if C3_CIS_RE_ACL_CONTROLLER_LEASE
#include "c3_acl_controller_noop.h"
#endif
#if C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT
#include "c3_acl_controller_preflight.h"
#endif
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
#include "c3_acl_epoch.h"
#include "c3_acl_protection.h"
#endif
#ifndef C3_CIS_RE_LEAN_BUILD
#define C3_CIS_RE_LEAN_BUILD 0
#endif
#if !C3_CIS_RE_LEAN_BUILD
#include "c3_rx_ring_probe.h"
#endif
#include "c3_bt_probe.h"
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE && !C3_CIS_RE_LEAN_BUILD
#include "c3_acl_bis_single.h"
#endif

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>

#include "esp_attr.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#if C3_CIS_RE_ACL_IDENTITY_PROBE
#include "c3_coex_identity.h"
#include "c3_acl_timing.h"
#if C3_CIS_RE_DUAL_BIS_RECOVERY
#include "c3_radio_jobs.h"
#endif
#endif
#if CONFIG_C3_CIS_RE_KERNEL_DISPATCH_WRAP_PROBE || \
    CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE
#include "c3_kernel_dispatch_probe.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/task.h"

#define PROBE_RING_CAPACITY 16u
#define PROBE_SAMPLE_PERIOD_MS 100u
#if C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE
#include "c3_activity_guard.h"
#endif
#if C3_CIS_RE_ACL_ADMISSION_SHADOW
#include "c3_rx_admission.h"
#include "c3_bis_rx_loop.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#endif
#if C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#endif
#if C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE
/* Two fresh identity snapshots add bounded task-only stack usage. */
#if C3_CIS_RE_ACL_ADMISSION_SHADOW || C3_CIS_RE_ACL_BACKING_OBSERVER
#define PROBE_SAMPLE_TASK_STACK_BYTES 3072u
#else
#define PROBE_SAMPLE_TASK_STACK_BYTES 2048u
#endif
#elif C3_CIS_RE_ACL_IDENTITY_PROBE
#define PROBE_SAMPLE_TASK_STACK_BYTES 2048u
#elif CONFIG_C3_CIS_RE_LLCP_TABLE_PROBE || \
    CONFIG_C3_CIS_RE_KERNEL_DISPATCH_WRAP_PROBE || \
    CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE
/* The combined LLCP table readback and kernel snapshot needs more than the
 * normal sampler stack. The failed 2026-09-29 image overflowed this task on
 * its first connected sample; measure the margin in the logger task. */
#define PROBE_SAMPLE_TASK_STACK_BYTES 1280u
#else
/* A 30-second ACL retest left only 100 bytes free with the former 768-byte
 * stack. Add 384 static bytes and retain task-side low-water reporting. */
#define PROBE_SAMPLE_TASK_STACK_BYTES 1152u
#endif
/* Formatted 64-bit UART logging overflowed this task's previous 768-byte
 * stack during the latest connected trace run. Match the proven trace task
 * budget and track the logger's observed low-water mark. */
#define PROBE_LOG_TASK_STACK_BYTES 2048u
#define PROBE_TASK_PRIORITY (tskIDLE_PRIORITY + 1u)
#define NO_CONNECTION_HANDLE UINT16_MAX

static const char *TAG = "c3_bt_probe";

#if CONFIG_C3_CIS_RE_LLCP_PACK_PROBE
void c3_llcp_pack_probe_run(void);
#endif

#if CONFIG_C3_CIS_RE_ALLOCATOR_OBSERVER
void c3_allocator_observer_start(void);
#endif

#if CONFIG_C3_CIS_RE_LLCP_FORMAT_ANCHOR
extern const char c3_cis_re_llcp_rsp_format[5];
#endif

#if !C3_CIS_RE_LEAN_BUILD
typedef struct {
    int64_t esp_time_us;
    uint64_t controller_time_us;
    uint32_t controller_coarse_half_slots;
    uint32_t controller_fine_hus;
    uint32_t event_counter;
#if CONFIG_C3_CIS_RE_KERNEL_DISPATCH_WRAP_PROBE || \
    CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE
    uint32_t kernel_dispatch_hook_installed;
    uint32_t kernel_dispatch_hook_calls;
    uint32_t kernel_dispatch_rx020b_seen;
    uint32_t kernel_dispatch_stock_override;
    uint32_t kernel_dispatch_handler_match;
    uint32_t kernel_dispatch_handler_mismatch;
    uint32_t kernel_dispatch_selected;
    uint32_t kernel_dispatch_delegated;
    uint32_t kernel_dispatch_last_dest_source;
#endif
#if C3_CIS_RE_ACL_IDENTITY_PROBE
    c3_coex_identity_t identity;
    c3_acl_timing_snapshot_t timing;
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    uint32_t epoch_second,epoch_current,epoch_previous,epoch_pass,epoch_fail;
    uint8_t epoch_window,epoch_previous_invalid,epoch_preflight;
    uint32_t epoch_fit,epoch_unfit;
#endif
#endif
#if C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE
    uint8_t freeze_state;
#endif
    uint16_t hci_handle;
    uint16_t lld_link_id;
} probe_record_t;
#endif

static StaticTask_t s_sample_task_tcb;
static StackType_t s_sample_task_stack[PROBE_SAMPLE_TASK_STACK_BYTES / sizeof(StackType_t)];
static TaskHandle_t s_sample_task;
#if !C3_CIS_RE_LEAN_BUILD
static StaticTask_t s_log_task_tcb;
static StackType_t s_log_task_stack[PROBE_LOG_TASK_STACK_BYTES / sizeof(StackType_t)];
static TaskHandle_t s_log_task;

static probe_record_t s_ring[PROBE_RING_CAPACITY];
static uint8_t s_ring_head;
static uint8_t s_ring_tail;
static uint32_t s_ring_dropped;
static portMUX_TYPE s_ring_mux = portMUX_INITIALIZER_UNLOCKED;
#endif

static uint16_t s_hci_handle = NO_CONNECTION_HANDLE;
static portMUX_TYPE s_link_mux = portMUX_INITIALIZER_UNLOCKED;
#if CONFIG_C3_CIS_RE_LLCP_TABLE_PROBE
static bool s_llcp_table_dumped;

/* Linked C3 map places the controller-owned r_modules_funcs_p pointer at this
 * address. btdm_controller_init allocates 976 bytes, stores the returned
 * pointer there, and copies the 976-byte r_modules_funcs_ro template. The
 * three byte offsets below come from ke_task.o call sites and modules_funcs.o
 * relocations. This probe only reads the global and table entries. */
#define C3_R_MODULES_FUNCS_P_GLOBAL UINT32_C(0x3fcdff88)
#define C3_KE_HANDLER_PRE_OFFSET    UINT32_C(0x3c4)
#define C3_KE_HANDLER_END_OFFSET    UINT32_C(0x3c8)
#define C3_KE_HANDLER_GET_OFFSET    UINT32_C(0x3cc)

/* ROM disassembly: no input arguments; returns table address in a0. The
 * selected C3 table is 29 records of {u32 message_id, u32 handler}, stride 8.
 * Read only the two control-message entries relevant to RX/TX confirmation. */
static void
llcp_handler_table_probe(void)
{
    register uint32_t table_address __asm__("a0");
    uint32_t rx_handler = 0;
    uint32_t tx_handler = 0;
    const volatile uint32_t *table;
    const volatile uint32_t *module_global;
    uint32_t module_table_address;
    uint32_t handler_pre = 0;
    uint32_t handler_end = 0;
    uint32_t handler_get = 0;

    __asm__ volatile (
        "call r_llc_msg_handler_tab_p_get"
        : "=r" (table_address)
        :
        : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory"
    );

    table = (const volatile uint32_t *)(uintptr_t)table_address;
    for (uint32_t i = 0; i < 29u; ++i) {
        uint32_t message_id = table[i * 2u];
        uint32_t handler = table[i * 2u + 1u];

        if (message_id == UINT32_C(0x020b)) {
            rx_handler = handler;
        } else if (message_id == UINT32_C(0x020c)) {
            tx_handler = handler;
        }
    }

    module_global = (const volatile uint32_t *)(uintptr_t)
        C3_R_MODULES_FUNCS_P_GLOBAL;
    module_table_address = *module_global;
    if (module_table_address != 0) {
        const volatile uint32_t *module_table =
            (const volatile uint32_t *)(uintptr_t)module_table_address;
        handler_pre = module_table[C3_KE_HANDLER_PRE_OFFSET / sizeof(uint32_t)];
        handler_end = module_table[C3_KE_HANDLER_END_OFFSET / sizeof(uint32_t)];
        handler_get = module_table[C3_KE_HANDLER_GET_OFFSET / sizeof(uint32_t)];
    }

    ESP_LOGI(TAG,
             "LLCP table read-only: table=0x%08" PRIx32
             " RX(020b)=0x%08" PRIx32 " TX_CFM(020c)=0x%08" PRIx32,
             table_address, rx_handler, tx_handler);
    ESP_LOGI(TAG,
             "module funcs read-only: global=0x%08" PRIx32
             " table=0x%08" PRIx32 " pre=0x%08" PRIx32
             " end=0x%08" PRIx32 " get=0x%08" PRIx32,
             C3_R_MODULES_FUNCS_P_GLOBAL, module_table_address,
             handler_pre, handler_end, handler_get);
}
#endif

/*
 * Capture the two return registers without inventing a C return type for the
 * undocumented ROM symbol. The RISC-V machine ABI and values are documented
 * in notes/controller_abi.md and notes/rom_symbols.md.
 */
static inline void IRAM_ATTR
controller_time_read(uint32_t *coarse, uint32_t *fine)
{
    register uint32_t a0_value __asm__("a0");
    register uint32_t a1_value __asm__("a1");

    __asm__ volatile (
        "call r_rwip_time_get"
        : "=r" (a0_value), "=r" (a1_value)
        :
        : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory"
    );

    *coarse = a0_value;
    *fine = a1_value;
}

void IRAM_ATTR c3_bt_probe_time_read(uint32_t *coarse, uint32_t *fine)
{
    controller_time_read(coarse, fine);
}

#if !C3_CIS_RE_LEAN_BUILD
/* One integer argument in a0, integer result in a0; no guessed C prototype. */
static inline uint32_t
connection_event_counter_read(uint32_t link_id)
{
    register uint32_t a0_value __asm__("a0") = link_id;

    __asm__ volatile (
        "call r_lld_con_event_counter_get"
        : "+r" (a0_value)
        :
        : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory"
    );

    return a0_value;
}

static bool
ring_push(const probe_record_t *record)
{
    bool stored = false;
    uint8_t next;

    portENTER_CRITICAL(&s_ring_mux);
    next = (uint8_t)((s_ring_head + 1u) % PROBE_RING_CAPACITY);
    if (next != s_ring_tail) {
        s_ring[s_ring_head] = *record;
        s_ring_head = next;
        stored = true;
    } else {
        ++s_ring_dropped;
    }
    portEXIT_CRITICAL(&s_ring_mux);

    return stored;
}

static bool
ring_pop(probe_record_t *record, uint32_t *dropped)
{
    bool available = false;

    portENTER_CRITICAL(&s_ring_mux);
    if (s_ring_tail != s_ring_head) {
        *record = s_ring[s_ring_tail];
        s_ring_tail = (uint8_t)((s_ring_tail + 1u) % PROBE_RING_CAPACITY);
        available = true;
    }
    *dropped = s_ring_dropped;
    portEXIT_CRITICAL(&s_ring_mux);

    return available;
}
#endif

static uint16_t
connected_handle_get(void)
{
    uint16_t handle;

    portENTER_CRITICAL(&s_link_mux);
    handle = s_hci_handle;
    portEXIT_CRITICAL(&s_link_mux);

    return handle;
}

#if !C3_CIS_RE_LEAN_BUILD
#if C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE
static uint16_t s_freeze_handle=NO_CONNECTION_HANDLE;
static unsigned s_freeze_wait, s_freeze_remaining;
static uint8_t s_freeze_state;
static bool s_freeze_held;
#if C3_CIS_RE_ACL_BACKING_OBSERVER
#include "c3_backing_observation.h"
/* Observe known layout2, without selecting it for the actual receiver. */
static const uint8_t s_backing_ids[7]={2,3,8,4,5,6,7};
static c3_backing_observation_t s_backing_first;
static bool backing_observe(uint16_t handle,bool final)
{
    c3_backing_observation_t fresh;
    bool valid=c3_coex_backing_observe(handle,s_backing_ids,7u,&fresh);
    if(valid && final)valid=c3_backing_observation_same(&s_backing_first,&fresh,handle,s_backing_ids,7u);
    ESP_LOGI(TAG,"ACL backing observation final=%u valid=%u (no record writes)",final,valid);
    if(valid && !final)s_backing_first=fresh;
    return valid;
}
#endif
static bool freeze_probe_acquire(uint16_t handle)
{
#if C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE
    return c3_activity_guard_acquire_acl_constructor(handle);
#elif C3_CIS_RE_ACL_RADIO_SCOPE_PROBE
    return c3_activity_guard_acquire_acl_radio(handle);
#else
    return c3_activity_guard_acquire_acl_probe(handle);
#endif
}
static bool freeze_probe_release(void)
{
#if C3_CIS_RE_ACL_RADIO_SCOPE_PROBE || C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE
    return c3_activity_guard_abort_acl_unstarted();
#else
    return c3_activity_guard_release_acl_probe();
#endif
}
static void freeze_probe_step(uint16_t handle)
{
    if(C3_CIS_RE_ACL_BIS_SINGLE_PROBE)return; /* Dedicated owner drives this test. */
    if(s_freeze_state==4u)return;
    if(handle!=s_freeze_handle) {
#if C3_CIS_RE_ACL_BACKING_STAGE_PROBE
        if(s_freeze_held){s_freeze_state=4u;return;}
#endif
        if(s_freeze_held && !freeze_probe_release()) {
            s_freeze_state=4u;return; /* Retain ambiguous guard ownership. */
        }
        s_freeze_held=false;s_freeze_handle=handle;s_freeze_wait=0u;s_freeze_state=0u;
    }
    if(handle==NO_CONNECTION_HANDLE)return;
    if(s_freeze_held) {
        if(--s_freeze_remaining==0u) {
            bool observed=true;
#if C3_CIS_RE_ACL_BACKING_OBSERVER
            observed=backing_observe(handle,true);
#endif
#if C3_CIS_RE_ACL_BACKING_STAGE_PROBE
            bool restored=c3_coex_backing_stage(handle,true);
            ESP_LOGI(TAG,"ACL backing stage restored=%u (no RF)",restored);
            if(!restored){s_freeze_state=4u;return;}
#endif
#if C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE
            bool discarded=c3_coex_constructor_image(true);
            ESP_LOGI(TAG,"ACL unpublished constructor discarded=%u",discarded);
            if(!discarded){s_freeze_state=4u;return;}
#endif
            if(freeze_probe_release()) {
                s_freeze_held=false;s_freeze_state=observed?2u:3u;
            } else s_freeze_state=4u;
        }
    } else if(!s_freeze_state && ++s_freeze_wait>=10u) {
        if(freeze_probe_acquire(handle)) {
            s_freeze_held=true;s_freeze_remaining=30u;s_freeze_state=1u;
#if C3_CIS_RE_ACL_BACKING_OBSERVER
            if(!backing_observe(handle,false)) {
                if(freeze_probe_release()) {s_freeze_held=false;s_freeze_state=3u;}
                else s_freeze_state=4u;
                return;
            }
#endif
#if C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE
            bool prepared=c3_coex_constructor_image(false);
            ESP_LOGI(TAG,"ACL unpublished constructor prepared=%u",prepared);
            if(!prepared){s_freeze_state=4u;return;}
#endif
#if C3_CIS_RE_ACL_BACKING_STAGE_PROBE
            bool staged=c3_coex_backing_stage(handle,false);
            ESP_LOGI(TAG,"ACL backing stage staged=%u template0=%u (no RF)",staged,
                (unsigned)C3_CIS_RE_ACL_TEMPLATE_STAGE_PROBE);
            if(!staged){s_freeze_state=4u;return;}
#endif
#if C3_CIS_RE_ACL_RADIO_SCOPE_PROBE || C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE
            /* Set0 was publicly removed on ACL connection. Try configuration
             * only, never start advertising. Native allocator must reject it
             * before initializing any of the protected free backing records. */
            /* Non-connectable avoids NimBLE's one-ACL host-capacity rejection
             * before the HCI command. This trial must reach the native guard. */
            const struct ble_gap_ext_adv_params p={
                .legacy_pdu=1,.itvl_min=0xa0,.itvl_max=0xa0,.channel_map=7,
                .own_addr_type=BLE_OWN_ADDR_PUBLIC,.primary_phy=BLE_HCI_LE_PHY_1M,
                .secondary_phy=BLE_HCI_LE_PHY_1M,.tx_power=127};
            int allocation=ble_gap_ext_adv_configure(0,&p,NULL,NULL,NULL);
            bool still_ready=c3_activity_guard_acl_radio_ready();
#if C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE
            bool claim_blocked=!c3_activity_guard_claim_acl_radio();
            ESP_LOGI(TAG,"ACL constructor scope RF claim blocked=%u",claim_blocked);
            if(!claim_blocked){s_freeze_state=4u;return;}
#endif
            ESP_LOGI(TAG,"ACL scope competing allocation rc=%d expected=%d ready=%u",
                allocation,BLE_HS_HCI_ERR(BLE_ERR_MEM_CAPACITY),still_ready);
            if(allocation!=BLE_HS_HCI_ERR(BLE_ERR_MEM_CAPACITY) || !still_ready) {
                s_freeze_state=4u;return;
            }
#endif
#if C3_CIS_RE_ACL_ADMISSION_SHADOW
            int listener=c3_bis_rx_host_listen_start();
            c3_bis_rx_start_t receipt={0};
            bool armed_shadow=listener==0 && c3_rx_admission_arm_acl_shadow(handle);
            bool started=armed_shadow && c3_bis_rx_start(19u,2u,&receipt);
            c3_rx_admission_disarm();
            unsigned verdict=c3_rx_admission_acl_shadow_result();
            int unlisten=listener==0?c3_bis_rx_host_listen_stop():listener;
            ESP_LOGI(TAG,"ACL shadow armed=%u verdict=%u started=%u submit=%d confirmed=%u result=%08" PRIx32 " listener=%d/%d",
                armed_shadow,verdict,started,receipt.submit_rc,receipt.confirmed,receipt.result,listener,unlisten);
            /* Unexpected success/transport ambiguity: retain the allocation
             * scope and stop this experiment; never continue toward RX. */
            if(!armed_shadow || started || receipt.submit_rc || !receipt.confirmed ||
               ((receipt.result>>16)&255u)!=12u || verdict!=3u || unlisten) {
                s_freeze_state=4u;return;
            }
#endif
        } else s_freeze_state=3u;
    }
}
#endif

#if C3_CIS_RE_ACL_IDENTITY_PROBE && C3_CIS_RE_ACL_EPOCH_OBSERVE
/* Only the sample task owns this diagnostic scratch; avoid another complete
 * snapshot on its compact stack. No native writes or scheduler publication. */
static c3_acl_timing_snapshot_t s_epoch_second;
static uint32_t s_epoch_previous,s_epoch_pass,s_epoch_fail,s_epoch_fit,s_epoch_unfit;
static c3_iso_scheduler_t s_epoch_model,s_epoch_workspace;
static c3_iso_sched_request_t s_epoch_requests[7];
static void epoch_geometry_sample(uint16_t handle,probe_record_t *record)
{
    uint32_t c,f,current=0;c3_iso_sched_block_t block;
    bool captured=c3_coex_acl_timing_capture(handle,&s_epoch_second);
    record->epoch_second=captured?s_epoch_second.lifecycle_epoch:0;
    c3_bt_probe_time_read(&c,&f);
    bool ok=captured && c3_acl_protection_build_tracked(&record->timing,
        &s_epoch_second,handle,(uint64_t)c*625u+f,2000u,2500u,2500u,&block);
    bool readable=c3_acl_epoch_current(&current);
    record->epoch_current=readable?current:0;
    record->epoch_previous=s_epoch_previous;
    record->epoch_previous_invalid=readable && s_epoch_previous && current!=s_epoch_previous;
    record->epoch_window=ok;
    if(ok)++s_epoch_pass;else ++s_epoch_fail;
    record->epoch_pass=s_epoch_pass;record->epoch_fail=s_epoch_fail;
    /* Sampler builds a model only; controller owns native publication.
     * Geometry is synthetic unless the cached real-BIS diagnostic is enabled. */
    uint64_t now=(uint64_t)c*625u+f;
#if C3_CIS_RE_ACL_CONTROLLER_RX
    const uint32_t prepare_hus=5500u; /* Extra mailbox/authorization margin. */
#elif C3_CIS_RE_ACL_CONTROLLER_NOOP_BATCH
    const uint32_t prepare_hus=5000u; /* Exercise all seven pending slots. */
#else
    const uint32_t prepare_hus=0u;
#endif
#if C3_CIS_RE_ACL_CONTROLLER_BIS
    (void)prepare_hus;
    bool live=c3_acl_controller_rx_request(now,&s_epoch_requests[0]);
#else
    for(unsigned i=0;i<7u;++i)s_epoch_requests[i]=(c3_iso_sched_request_t){
        .start_hus=(now+prepare_hus+i*2396u)%C3_ISO_SCHED_WRAP,.duration_hus=i<6u?2300u:2700u,
        .token=i+1u,.bis=i<6u?i/3u+1u:0u,.copy=i<6u?i%3u:0u,.payload_count=1};
#endif
    s_epoch_model=(c3_iso_scheduler_t){0};
    /* The non-repeating RX recorder submits only slot0 (noop_try planned=1).
     * Model that exact workload; seven synthetic reservations unnecessarily
     * refuse short Mac ACL intervals even though six are never submitted.
     * Keep the original seven-opportunity model for other diagnostics. */
    const unsigned request_count=(C3_CIS_RE_ACL_CONTROLLER_BIS ||
        (C3_CIS_RE_ARBITER_RECEIPT_REPLAY && C3_CIS_RE_ACL_CONTROLLER_RX &&
         !C3_CIS_RE_ACL_CONTROLLER_REPEAT))?1u:7u;
    bool ready=
#if C3_CIS_RE_ACL_CONTROLLER_BIS
        live &&
#endif
        c3_iso_scheduler_load_workspace(&s_epoch_model,1,s_epoch_requests,request_count,
        NULL,0,now,3075u,&s_epoch_workspace);
    bool fits=ok && ready && c3_acl_protection_before_anchor(&s_epoch_model,1,
        &record->timing,&s_epoch_second,handle,now,2000u,2500u,2500u,3075u);
    record->epoch_preflight=fits;
#if C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT
    if(fits && c3_acl_controller_preflight_offer(handle,&s_epoch_second,&s_epoch_model)) {
#if C3_CIS_RE_ACL_PREFLIGHT_WAKE
        /* Supported read-only HCI RSSI roundtrip from this normal task. Merely
         * prompt controller work; failure does not cancel/reuse the mailbox. */
        (void)c3_coex_acl_barrier(handle);
#endif
    }
#endif
    if(fits)++s_epoch_fit;else ++s_epoch_unfit;
    record->epoch_fit=s_epoch_fit;record->epoch_unfit=s_epoch_unfit;
    if(readable)s_epoch_previous=current;
}
#endif
#endif

static void
sample_task(void *arg)
{
    (void)arg;
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    ESP_LOGI(TAG,"experimental stream owner ready; no per-packet HCI wake");
    for(;;) {
        c3_acl_controller_noop_owner_poll(connected_handle_get());
        c3_acl_controller_stream_wake();
        (void)ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(1));
    }
#else
    TickType_t wake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(PROBE_SAMPLE_PERIOD_MS);
    ESP_LOGI(TAG, "read-only sample task started; waiting for ACL");

    for (;;) {
        uint16_t handle = connected_handle_get();
#if C3_CIS_RE_ACL_CONTROLLER_BUFFERED
        c3_acl_controller_preflight_collect();
#endif
#if C3_CIS_RE_ACL_CONTROLLER_LEASE
        c3_acl_controller_noop_owner_poll(handle);
#endif
#if C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE
        freeze_probe_step(handle);
#endif

        /* A NimBLE/HCI handle is an identifier, not a zero-based slot count. */
        if (handle != NO_CONNECTION_HANDLE) {
            probe_record_t record = {0};

#if CONFIG_C3_CIS_RE_LLCP_TABLE_PROBE
            if (!s_llcp_table_dumped) {
                llcp_handler_table_probe();
                s_llcp_table_dumped = true;
            }
#endif

            record.hci_handle = handle;
#if C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE
            record.freeze_state = s_freeze_state;
#endif
            /* Static peripheral setup evidence maps this handle to LLD slot. */
            record.lld_link_id = handle;
            controller_time_read(&record.controller_coarse_half_slots,
                                 &record.controller_fine_hus);
            record.controller_time_us =
                (((uint64_t)record.controller_coarse_half_slots * 625u) +
                 record.controller_fine_hus) / 2u;
#if C3_CIS_RE_ACL_IDENTITY_PROBE
            if (!c3_coex_acl_timing_capture(handle, &record.timing)) {
                record.identity.flags = 0u;
                record.event_counter = UINT32_MAX;
            } else {
                record.identity=record.timing.identity;
                record.event_counter = record.identity.event_counter;
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
                epoch_geometry_sample(handle,&record);
#endif
            }
#else
            record.event_counter = connection_event_counter_read(handle);
#endif
#if CONFIG_C3_CIS_RE_KERNEL_DISPATCH_WRAP_PROBE || \
    CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE
            c3_kernel_dispatch_probe_snapshot(
                &record.kernel_dispatch_hook_installed,
                &record.kernel_dispatch_hook_calls,
                &record.kernel_dispatch_rx020b_seen,
                &record.kernel_dispatch_stock_override,
                &record.kernel_dispatch_handler_match,
                &record.kernel_dispatch_handler_mismatch,
                &record.kernel_dispatch_selected,
                &record.kernel_dispatch_delegated,
                &record.kernel_dispatch_last_dest_source);
#endif
            record.esp_time_us = esp_timer_get_time();
            (void)ring_push(&record);
        }

        vTaskDelayUntil(&wake, period);
    }
#endif
}

#if !C3_CIS_RE_LEAN_BUILD
static void
log_task(void *arg)
{
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    (void)arg;
    for(;;){c3_acl_controller_preflight_drain();vTaskDelay(pdMS_TO_TICKS(1000));}
#endif
    probe_record_t record;
    uint32_t dropped;
    uint32_t logged_records = 0;
    uint32_t minimum_free_stack_bytes = UINT32_MAX;
    uint32_t minimum_sample_free_stack_bytes = UINT32_MAX;
#if CONFIG_C3_CIS_RE_KERNEL_DISPATCH_WRAP_PROBE || \
    CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE
    bool kernel_hook_reported = false;
#endif

    (void)arg;
    ESP_LOGI(TAG, "record logger task started");

    for (;;) {
#if C3_CIS_RE_ACL_BIS_SINGLE_PROBE
        c3_acl_bis_progress_drain();
#endif
        bool available = ring_pop(&record, &dropped);

        if (available) {
#if CONFIG_C3_CIS_RE_KERNEL_DISPATCH_WRAP_PROBE || \
    CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE
            if (!kernel_hook_reported && record.kernel_dispatch_hook_calls != 0u) {
                ESP_LOGI(TAG,
                         "kernel dispatch installed=%" PRIu32
                         " getter_calls=%" PRIu32
                         " rx020b_selected=%" PRIu32
                         " rx020b_delegated=%" PRIu32,
                         record.kernel_dispatch_hook_installed,
                         record.kernel_dispatch_hook_calls,
                         record.kernel_dispatch_selected,
                         record.kernel_dispatch_delegated);
                kernel_hook_reported = true;
            }
#endif
            ESP_LOGI(TAG,
                     "ACL handle=%u link_id=%u event=%u ctrl=(%u,%u) ctrl_us=%llu esp_us=%lld dropped=%u",
                     (unsigned)record.hci_handle,
                     (unsigned)record.lld_link_id,
                     (unsigned)record.event_counter,
                     (unsigned)record.controller_coarse_half_slots,
                     (unsigned)record.controller_fine_hus,
                     (unsigned long long)record.controller_time_us,
                     (long long)record.esp_time_us,
                     (unsigned)dropped);
#if C3_CIS_RE_ACL_IDENTITY_PROBE
            if (logged_records % 10u == 0u) {
#if C3_CIS_RE_RX_RING_PROBE
                /* Identity diagnostics do not run the playback trace drainer.
                 * Compile-time selection keeps this ring single-consumer. */
                c3_rx_ring_probe_log();
#endif
                const c3_coex_identity_t *s = &record.identity;
                const c3_acl_timing_snapshot_t *t=&record.timing;
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
                ESP_LOGI(TAG,"ACL epoch event=%" PRIu32 " first=%" PRIu32 " second=%" PRIu32
                    " current=%" PRIu32 " previous=%" PRIu32 " old_invalid=%u geometry=%u pass/fail=%" PRIu32 "/%" PRIu32,
                    record.event_counter,t->lifecycle_epoch,record.epoch_second,record.epoch_current,
                    record.epoch_previous,record.epoch_previous_invalid,record.epoch_window,record.epoch_pass,record.epoch_fail);
#if C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT
                c3_acl_controller_preflight_drain();
#endif
                ESP_LOGI(TAG,"ACL preflight synthetic=%u fit/unfit=%" PRIu32 "/%" PRIu32 " native_calls=0",
                    record.epoch_preflight,record.epoch_fit,record.epoch_unfit);
#endif
                ESP_LOGI(TAG,"ACL duration hus=%" PRIu32 " stored_min=%" PRIu32 " ECO_calc=%" PRIu32
                    " valid=%u config21=%u update=%08" PRIx32,
                    t->duration_hus,t->minimum_hus,t->eco_formula_hus,t->calculation_valid,
                    t->config21,t->update_callback);
                ESP_LOGI(TAG,"ACL raw136/138=%u/%u raw147/148=%u/%u fixed=%u margin=%u",
                    t->raw136,t->raw138,t->raw147,t->raw148,t->fixed_time,t->private_margin);
                ESP_LOGI(TAG, "coex identity flags=%u count=%u links=%03x candidate=%u env=%08" PRIx32
                    " record=%08" PRIx32 " raw_id=%04x self_id=%u cycles=%" PRIu32,
                    s->flags, s->count, s->link_mask, record.hci_handle,
                    s->link_env, s->record, s->record_id, s->link_id, s->capture_cycles);
                ESP_LOGI(TAG, "coex raw control=%04x phy=%04x window=%04x states=%u/%u/%u/%u/%u/%u/%u/%u/%u/%u",
                    s->control, s->phy, s->window, s->states[0],s->states[1],s->states[2],s->states[3],s->states[4],
                    s->states[5],s->states[6],s->states[7],s->states[8],s->states[9]);
                ESP_LOGI(TAG, "coex scheduler pending/active/secondary=%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32
                    " queue=%u/%u/%u valid=%u callback=%08" PRIx32 " context=%08" PRIx32,
                    s->arbiter_pending,s->arbiter_active,s->arbiter_secondary,s->consumer,s->producer,s->outstanding,
                    s->head_valid,s->queue_callback,s->queue_context);
#if C3_CIS_RE_ACL_ALLOC_FREEZE_PROBE
                ESP_LOGI(TAG,"coex allocation probe state=%u (1=frozen,2=released,3=refused,4=retained failure)",record.freeze_state);
                c3_activity_guard_log();
#endif
                c3_coex_backing_plan_t plan = {0};
                c3_coex_plan_result_t rc = c3_coex_backing_plan(s,record.hci_handle,7u,&plan);
                ESP_LOGI(TAG,"coex proposed backing result=%u mask=%03x IDs=%u/%u/%u/%u/%u/%u/%u (not admission)",
                    (unsigned)rc,plan.mask,plan.activity[0],plan.activity[1],plan.activity[2],
                    plan.activity[3],plan.activity[4],plan.activity[5],plan.activity[6]);
#if C3_CIS_RE_DUAL_BIS_RECOVERY
                for(unsigned base=1u;base<=3u;++base) {
                    uint8_t activities[7];c3_coex_backing_plan_t ordered={0};
                    for(unsigned i=0;i<7u;++i)activities[i]=c3_radio_jobs_dual_activity(base,i);
                    c3_coex_plan_result_t verdict=c3_coex_backing_ordered(s,record.hci_handle,
                        activities,7u,&ordered);
                    ESP_LOGI(TAG,"coex layout=%u result=%u mask=%03x (observation only)",
                        base,(unsigned)verdict,ordered.mask);
                }
#endif
            }
#endif
            uint32_t free_stack_bytes =
                (uint32_t)uxTaskGetStackHighWaterMark(NULL);
            if (free_stack_bytes < minimum_free_stack_bytes) {
                minimum_free_stack_bytes = free_stack_bytes;
            }
            if (++logged_records % 50u == 0u) {
                uint32_t sample_free_stack_bytes =
                    (uint32_t)uxTaskGetStackHighWaterMark(s_sample_task);
                if (sample_free_stack_bytes < minimum_sample_free_stack_bytes) {
                    minimum_sample_free_stack_bytes = sample_free_stack_bytes;
                }
                ESP_LOGI(TAG, "logger minimum free stack=%" PRIu32 " bytes",
                         minimum_free_stack_bytes);
                ESP_LOGI(TAG, "sampler minimum free stack=%" PRIu32 " bytes",
                         minimum_sample_free_stack_bytes);
#if CONFIG_C3_CIS_RE_KERNEL_DISPATCH_WRAP_PROBE || \
    CONFIG_C3_CIS_RE_KERNEL_LLCP_RX_DELEGATE_PROBE
                ESP_LOGI(TAG,
                         "kernel dispatch totals getter=%" PRIu32
                         " rx020b=%" PRIu32 " stock_override=%" PRIu32
                         " handler_match=%" PRIu32
                         " handler_mismatch=%" PRIu32
                         " selected=%" PRIu32 " delegated=%" PRIu32
                         " last_dest=0x%04" PRIx32 " last_src=0x%04" PRIx32,
                         record.kernel_dispatch_hook_calls,
                         record.kernel_dispatch_rx020b_seen,
                         record.kernel_dispatch_stock_override,
                         record.kernel_dispatch_handler_match,
                         record.kernel_dispatch_handler_mismatch,
                         record.kernel_dispatch_selected,
                         record.kernel_dispatch_delegated,
                         record.kernel_dispatch_last_dest_source & UINT32_C(0xffff),
                         record.kernel_dispatch_last_dest_source >> 16);
#endif
            }
        } else {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
}
#endif

void
c3_bt_probe_start(void)
{
#if C3_CIS_RE_LEAN_BUILD
    if (s_sample_task != NULL) {
        return;
    }
#else
    if (s_sample_task != NULL || s_log_task != NULL) {
        return;
    }
#endif

#if CONFIG_C3_CIS_RE_LLCP_FORMAT_ANCHOR
    /* This task-side diagnostic reference retains the descriptor in the ELF. */
    ESP_LOGI(TAG, "offline LLCP format anchor=%p", (const void *)c3_cis_re_llcp_rsp_format);
#endif

#if CONFIG_C3_CIS_RE_LLCP_PACK_PROBE
    c3_llcp_pack_probe_run();
#endif

#if CONFIG_C3_CIS_RE_ALLOCATOR_OBSERVER
    c3_allocator_observer_start();
#endif

#if C3_CIS_RE_RX_RING_PROBE && !C3_CIS_RE_LEAN_BUILD
    c3_rx_ring_probe_init();
#endif

#if !C3_CIS_RE_LEAN_BUILD
    s_log_task = xTaskCreateStatic(log_task, "c3_probe_log",
                                   sizeof(s_log_task_stack), NULL,
                                   PROBE_TASK_PRIORITY, s_log_task_stack,
                                   &s_log_task_tcb);
#endif
    s_sample_task = xTaskCreateStatic(sample_task, "c3_probe_sample",
                                      sizeof(s_sample_task_stack), NULL,
                                      C3_CIS_RE_ACL_CONTROLLER_STREAM?(configMAX_PRIORITIES - 3u):PROBE_TASK_PRIORITY, s_sample_task_stack,
                                      &s_sample_task_tcb);
#if C3_CIS_RE_LEAN_BUILD
    if (s_sample_task == NULL) {
        ESP_LOGE(TAG, "static task creation failed");
    }
#else
    if (s_log_task == NULL || s_sample_task == NULL) {
        ESP_LOGE(TAG, "static task creation failed");
    }
#endif
}

void
c3_bt_probe_link_up(uint16_t hci_handle)
{
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    c3_acl_epoch_transition_begin();
#endif
    portENTER_CRITICAL(&s_link_mux);
    s_hci_handle = hci_handle;
    portEXIT_CRITICAL(&s_link_mux);
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    c3_acl_epoch_transition_end();
#endif
}

void
c3_bt_probe_link_down(void)
{
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    c3_acl_epoch_transition_begin();
#endif
    portENTER_CRITICAL(&s_link_mux);
    s_hci_handle = NO_CONNECTION_HANDLE;
    portEXIT_CRITICAL(&s_link_mux);
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    c3_acl_epoch_transition_end();
#endif
}
