#include "sdkconfig.h"
#include "c3_llcp_hook.h"

#if !CONFIG_C3_CIS_RE_PROCEDURE_OBSERVER
void c3_llcp_link_policy_publish(uint16_t handle, uint16_t interval,
                                  bool encrypted, bool new_session)
{
    (void)handle; (void)interval; (void)encrypted; (void)new_session;
}
#endif

#if CONFIG_C3_CIS_RE_LLCP_WRAP

#include "c3_llcp_hook.h"
#include "c3_cis.h"
#include "c3_task_handoff.h"
#if CONFIG_C3_CIS_RE_PROCEDURE_OBSERVER
#include "c3_cis_procedure.h"
#include "esp_timer.h"
#endif
#if CONFIG_C3_CIS_RE_FIXED_RECORD_REJECT
#include "c3_allocator_observer.h"
#endif

#include <inttypes.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdint.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TRACE_RING_DEPTH 4u
#define TRACE_TASK_STACK_BYTES 3072u
#define LLCP_RX_DESC_LENGTH_OFFSET 2u
#define LLCP_RX_DESC_EMI_OFFSET_OFFSET 4u
#define LLCP_RX_DESC_PDU_POINTER_OFFSET 8u
#define IP_FUNC_RX_BUFFER_FREE_OFFSET 0x104u
#define IP_FUNC_LLCP_RX_PING_RESTART_OFFSET 0x610u
#define PLF_FUNC_EXT_OPTIONS_GET_OFFSET 0x0f0u
#define EXT_OPTIONS_RX_PING_RESTART_OFFSET 32u
#define LL_FEATURE_REQ_OPCODE 0x08u
#define LL_FEATURE_RSP_OPCODE 0x09u
#define LL_CIS_REQ_OPCODE 0x1fu
#define LL_CIS_TERMINATE_OPCODE 0x22u
#define LL_ERROR_UNSUPPORTED_REMOTE_FEATURE 0x1au
#define LLC_ENV_STATE_OFFSET 68u
#define LLC_ENV_SLOT_COUNT 10u

static const char *TAG = "c3_llcp_tap";

/*
 * Raw descriptor facts recovered from the selected C3 controller callsite:
 * a1+2 is loaded as the PDU length byte, a1+8 as the 32-bit payload pointer;
 * the PDU begins with its LL control opcode. a2 is preserved by the wrapper
 * and the stock handler extracts (a2 >> 8) as its LLC array index.
 * These are raw accesses, not a declaration of the controller descriptor ABI.
 */
typedef struct {
    atomic_uchar head;
    atomic_uchar tail;
    atomic_uint dropped;
    c3_llcp_trace_record_t records[TRACE_RING_DEPTH];
} trace_ring_t;

static DRAM_ATTR trace_ring_t s_trace;
static StaticTask_t s_trace_task_tcb;
static StackType_t s_trace_task_stack[TRACE_TASK_STACK_BYTES / sizeof(StackType_t)];

#if CONFIG_C3_CIS_RE_PROCEDURE_OBSERVER
static atomic_uint s_link_policy;
void c3_llcp_link_policy_publish(uint16_t handle, uint16_t interval,
                                  bool encrypted, bool new_session)
{
    uint32_t old = atomic_load_explicit(&s_link_policy, memory_order_relaxed);
    uint32_t epoch = (old >> 26) + (new_session ? 1u : 0u);
    uint32_t policy = (epoch & 63u) << 26;
    if (handle < 10u && interval >= 6u && interval <= 3200u) {
        policy |= handle | ((uint32_t)interval << 8) |
                  ((uint32_t)encrypted << 24) | (1u << 25);
    }
    atomic_store_explicit(&s_link_policy, policy, memory_order_release);
}
#endif

extern uintptr_t r_ip_funcs_p;
extern uintptr_t r_plf_funcs_p;
extern uintptr_t llc_env[];
extern uintptr_t __real_r_lld_llcp_rx_ind_handler_hack(uintptr_t arg0,
                                                        uintptr_t arg1,
                                                        uintptr_t arg2);

#if CONFIG_C3_CIS_RE_REJECT_UNSUPPORTED
/*
 * Raw C3 archive ABI, kept local to this reverse-engineering component.
 * ROM 0x40010c38 uses a0=index, a1=RejectOpcode, a2=ErrorCode.
 * a3 is forwarded unchanged as the LLCP sender's a2 and stored at TX
 * record +4. ROM lld_llcp_tx_cfm_handler (0x4001117c..0x40011188)
 * calls that nonzero word with a0=index, a1=opcode. Zero skips the callback.
 * This is a raw optional acknowledgement callback address, not an IP-table
 * pointer. Use zero; this rejection does not own a controller procedure.
 */
extern void r_llc_ll_reject_ind_pdu_send(uint32_t llc_index,
                                         uint32_t reject_opcode,
                                         uint32_t error_code,
                                         uintptr_t raw_ack_callback);
#endif

static inline IRAM_ATTR __attribute__((always_inline)) uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline IRAM_ATTR __attribute__((always_inline)) uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

/*
 * Mirror the stock LLCP handler's final RX-buffer release call. The archive
 * callsite passes the raw EMI offset from message +4 in a0 and the translated
 * pointer from message +8 in a1 to IP-table slot +0x104 (r_ble_util_buf_rx_free).
 * Return value is ignored there. This is a recovered machine call shape, not a
 * public controller API. If the runtime slot is unavailable, the caller must
 * delegate to stock so its cleanup path still runs.
 */
static inline IRAM_ATTR __attribute__((always_inline)) bool release_rx_buffer(
    uint16_t raw_emi_offset, const uint8_t *pdu, uintptr_t release_fn)
{
    register uintptr_t a0_value __asm__("a0") = raw_emi_offset;
    register uintptr_t a1_value __asm__("a1") = (uintptr_t)pdu;

    if (release_fn == 0u) {
        return false;
    }

    __asm__ volatile (
        "jalr ra, %2"
        : "+r" (a0_value), "+r" (a1_value)
        : "r" (release_fn)
        : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory"
    );
    return true;
}

/* Raw call shapes recovered from the stock handler's common exit. */
static inline IRAM_ATTR __attribute__((always_inline)) uintptr_t call_noarg(
    uintptr_t function)
{
    register uintptr_t a0_value __asm__("a0");

    __asm__ volatile (
        "jalr ra, %1"
        : "=r" (a0_value)
        : "r" (function)
        : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory"
    );
    return a0_value;
}

static inline IRAM_ATTR __attribute__((always_inline)) void call_onearg(
    uintptr_t function, uintptr_t argument)
{
    register uintptr_t a0_value __asm__("a0") = argument;

    __asm__ volatile (
        "jalr ra, %1"
        : "+r" (a0_value)
        : "r" (function)
        : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory"
    );
}

static IRAM_ATTR void trace_push(uint32_t raw_arg2, const uint8_t *pdu, uint8_t length,
                                 uint8_t flags, uint8_t llc_state_raw,
                                 uint8_t llc_state_valid)
{
    uint8_t head = atomic_load_explicit(&s_trace.head, memory_order_relaxed);
    uint8_t tail = atomic_load_explicit(&s_trace.tail, memory_order_acquire);
    uint8_t copied = length;
    c3_llcp_trace_record_t *record;

    if ((uint8_t)(head - tail) >= TRACE_RING_DEPTH) {
        uint32_t dropped = atomic_load_explicit(&s_trace.dropped, memory_order_relaxed);
        atomic_store_explicit(&s_trace.dropped, dropped + 1u, memory_order_relaxed);
        return;
    }

    record = &s_trace.records[head & (TRACE_RING_DEPTH - 1u)];
    if (copied > C3_LLCP_TRACE_PDU_MAX) {
        copied = C3_LLCP_TRACE_PDU_MAX;
    }
    record->raw_arg2 = raw_arg2;
#if CONFIG_C3_CIS_RE_PROCEDURE_OBSERVER
    record->link_policy = atomic_load_explicit(&s_link_policy, memory_order_acquire);
    record->observed_us = (uint64_t)esp_timer_get_time();
    record->event_counter = 0u;
    uint32_t index = raw_arg2 >> 8;
    if (index < 10u && llc_env[index] != 0u &&
        (flags & C3_LLCP_TRACE_FLAG_SYNTHETIC) == 0u) {
        register uint32_t counter __asm__("a0") = index;
        __asm__ volatile ("call r_lld_con_event_counter_get" : "+r" (counter) : :
            "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
            "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
        record->event_counter = (uint16_t)counter;
    }
#endif
#if CONFIG_C3_CIS_RE_LLCP_CONTEXT_PROBE
    record->task_handle = (uint32_t)(uintptr_t)xTaskGetCurrentTaskHandle();
    record->in_isr = (uint32_t)xPortInIsrContext();
#endif
    record->opcode = pdu[0];
    record->pdu_length = length;
    record->copied_length = copied;
    record->flags = flags | (copied == length ? 0u : C3_LLCP_TRACE_FLAG_TRUNCATED);
    record->llc_state_raw = llc_state_raw;
    record->llc_state_valid = llc_state_valid;
    for (uint8_t i = 0; i < copied; i++) {
        record->pdu[i] = pdu[i];
    }
    atomic_store_explicit(&s_trace.head, (uint8_t)(head + 1u), memory_order_release);
}

bool c3_llcp_trace_pop(c3_llcp_trace_record_t *record)
{
    uint8_t tail;

    if (record == NULL) {
        return false;
    }
    tail = atomic_load_explicit(&s_trace.tail, memory_order_relaxed);
    if (tail == atomic_load_explicit(&s_trace.head, memory_order_acquire)) {
        return false;
    }
    *record = s_trace.records[tail & (TRACE_RING_DEPTH - 1u)];
    atomic_store_explicit(&s_trace.tail, (uint8_t)(tail + 1u), memory_order_release);
    return true;
}

uint32_t c3_llcp_trace_dropped(void)
{
    return atomic_load_explicit(&s_trace.dropped, memory_order_relaxed);
}

/*
 * Controller dispatch hook. CIS opcodes are captured and consumed because
 * the stock C3 table has no handlers for 0x1f..0x22. All other control PDUs
 * are delegated unchanged. With REJECT_UNSUPPORTED disabled, this is
 * diagnostic containment only. The optional reject experiment is separate
 * uses the recovered send/ack path; its runtime safety is tested separately.
 */
IRAM_ATTR uintptr_t __wrap_r_lld_llcp_rx_ind_handler_hack(uintptr_t arg0,
                                                           uintptr_t arg1,
                                                           uintptr_t arg2)
{
    const uint8_t *descriptor = (const uint8_t *)arg1;

    if (descriptor != NULL) {
        uint8_t length = descriptor[LLCP_RX_DESC_LENGTH_OFFSET];
        uint16_t raw_emi_offset = read_le16(&descriptor[LLCP_RX_DESC_EMI_OFFSET_OFFSET]);
        uint32_t payload_addr = read_le32(&descriptor[LLCP_RX_DESC_PDU_POINTER_OFFSET]);
        const uint8_t *pdu = (const uint8_t *)(uintptr_t)payload_addr;

#if CONFIG_C3_CIS_RE_LLCP_STATE_SNAPSHOT
        if (length != 0u && pdu != NULL &&
            (pdu[0] == LL_FEATURE_REQ_OPCODE || pdu[0] == LL_FEATURE_RSP_OPCODE)) {
            uint8_t llc_state_raw = 0u;
            uint8_t llc_state_valid = 0u;
            uint32_t llc_index = (uint32_t)(arg2 >> 8);

            if (llc_index < LLC_ENV_SLOT_COUNT) {
                uintptr_t llc_env_address =
                    ((const volatile uintptr_t *)llc_env)[llc_index];
                if (llc_env_address != 0u) {
                    llc_state_raw =
                        *(const volatile uint8_t *)(llc_env_address +
                                                    LLC_ENV_STATE_OFFSET);
                    llc_state_valid = 1u;
                }
            }
            trace_push((uint32_t)arg2, pdu, length, 0u,
                       llc_state_raw, llc_state_valid);
            return __real_r_lld_llcp_rx_ind_handler_hack(arg0, arg1, arg2);
        }
#endif

        if (length != 0u && pdu != NULL) {
            uint8_t opcode = pdu[0];
            if (opcode >= LL_CIS_REQ_OPCODE && opcode <= LL_CIS_TERMINATE_OPCODE) {
                uintptr_t ip_funcs = r_ip_funcs_p;
                uintptr_t plf_funcs = r_plf_funcs_p;
                uintptr_t release_fn = 0u;
                uintptr_t options_get_fn = 0u;
                uintptr_t ping_restart_fn = 0u;
                uintptr_t options_address;
                bool restart_ping;
                uint8_t llc_state_raw = 0u;
                uint8_t llc_state_valid = 0u;

                if (ip_funcs != 0u) {
                    const volatile uintptr_t *table =
                        (const volatile uintptr_t *)ip_funcs;
                    release_fn = table[IP_FUNC_RX_BUFFER_FREE_OFFSET / sizeof(uintptr_t)];
                    ping_restart_fn =
                        table[IP_FUNC_LLCP_RX_PING_RESTART_OFFSET / sizeof(uintptr_t)];
                }
                if (plf_funcs != 0u) {
                    const volatile uintptr_t *table =
                        (const volatile uintptr_t *)plf_funcs;
                    options_get_fn =
                        table[PLF_FUNC_EXT_OPTIONS_GET_OFFSET / sizeof(uintptr_t)];
                }
                if (release_fn == 0u || options_get_fn == 0u) {
                    return __real_r_lld_llcp_rx_ind_handler_hack(arg0, arg1, arg2);
                }
                options_address = call_noarg(options_get_fn);
                if (options_address == 0u) {
                    return __real_r_lld_llcp_rx_ind_handler_hack(arg0, arg1, arg2);
                }
                restart_ping = ((const volatile uint8_t *)options_address)
                                   [EXT_OPTIONS_RX_PING_RESTART_OFFSET] != 0u;
                if (restart_ping && ping_restart_fn == 0u) {
                    return __real_r_lld_llcp_rx_ind_handler_hack(arg0, arg1, arg2);
                }

#if CONFIG_C3_CIS_RE_LLCP_STATE_SNAPSHOT
                uint32_t llc_index = (uint32_t)(arg2 >> 8);
                if (llc_index < LLC_ENV_SLOT_COUNT) {
                    uintptr_t llc_env_address =
                        ((const volatile uintptr_t *)llc_env)[llc_index];
                    if (llc_env_address != 0u) {
                        llc_state_raw =
                            *(const volatile uint8_t *)(llc_env_address +
                                                        LLC_ENV_STATE_OFFSET);
                        llc_state_valid = 1u;
                    }
                }
#endif
                trace_push((uint32_t)arg2, pdu, length, 0u,
                           llc_state_raw, llc_state_valid);
#if CONFIG_C3_CIS_RE_REJECT_UNSUPPORTED
                if (opcode == LL_CIS_REQ_OPCODE) {
                    uint32_t llc_index = (uint32_t)(arg2 >> 8);
#if CONFIG_C3_CIS_RE_FIXED_RECORD_REJECT
                    (void)c3_allocator_fixed_reject(llc_index);
#else
                    r_llc_ll_reject_ind_pdu_send(
                        llc_index, LL_CIS_REQ_OPCODE,
                        LL_ERROR_UNSUPPORTED_REMOTE_FEATURE, 0u);
#endif
                }
#endif
                (void)release_rx_buffer(raw_emi_offset, pdu, release_fn);
                if (restart_ping) {
                    call_onearg(ping_restart_fn, (uint32_t)(arg2 >> 8));
                }
                return 0u;
            }
        }
    }

    return __real_r_lld_llcp_rx_ind_handler_hack(arg0, arg1, arg2);
}

static void trace_task(void *arg)
{
    c3_llcp_trace_record_t record;
#if CONFIG_C3_CIS_RE_PROCEDURE_OBSERVER
    c3_cis_procedure_t procedure;
    c3_cis_procedure_init(&procedure);
#endif
    uint32_t reported_dropped = 0u;
    (void)arg;

    ESP_LOGI(TAG, "trace task ready; stack_bytes=%u", (unsigned)sizeof(s_trace_task_stack));

    for (;;) {
        while (c3_llcp_trace_pop(&record)) {
#if CONFIG_C3_CIS_RE_LLCP_CONTEXT_PROBE
            uintptr_t offload_task = c3_task_handoff_probe_task_handle();
            ESP_LOGI(TAG, "RX context task=0x%08" PRIx32 " isr=%" PRIu32
                          " offload_task=0x%08" PRIx32 " same_task=%u synthetic=%u",
                     record.task_handle, record.in_isr, (uint32_t)offload_task,
                     offload_task != 0u && offload_task == record.task_handle,
                     !!(record.flags & C3_LLCP_TRACE_FLAG_SYNTHETIC));
#endif
            ESP_LOGI(TAG, "%s CIS LLCP opcode=0x%02x len=%u raw_arg2=0x%08" PRIx32
                          " llc_state_raw=%s0x%02x selector=%u",
                     (record.flags & C3_LLCP_TRACE_FLAG_SYNTHETIC) ? "synthetic" : "captured",
                     record.opcode, record.pdu_length, record.raw_arg2,
                     record.llc_state_valid ? "" : "invalid/",
                     record.llc_state_raw,
                     (record.llc_state_raw >> 2) & 3u);
            ESP_LOG_BUFFER_HEX_LEVEL(TAG, record.pdu, record.copied_length, ESP_LOG_INFO);

            /* Decode only the copied task-owned record, never controller memory. */
            if (record.opcode == LL_CIS_REQ_OPCODE &&
                record.pdu_length == 36u && record.copied_length == 36u &&
                (record.flags & C3_LLCP_TRACE_FLAG_TRUNCATED) == 0u) {
                c3_cis_req_params_t request;
                c3_cis_result_t parse_result =
                    c3_cis_parse_request(&record.pdu[1], 35u, &request);

                if (parse_result == C3_CIS_OK) {
                    c3_cis_result_t profile_result = c3_cis_validate_request(&request);
#if CONFIG_C3_CIS_RE_PROCEDURE_OBSERVER
                    uint32_t policy = record.link_policy;
                    c3_cis_result_t gate = C3_CIS_ERR_STATE;
                    /* This replay owns no native record and cannot transmit. */
                    c3_cis_procedure_init(&procedure);
                    if ((record.flags & C3_LLCP_TRACE_FLAG_SYNTHETIC) == 0u &&
                        policy == atomic_load_explicit(&s_link_policy, memory_order_acquire) &&
                        (policy & (1u << 25)) != 0u &&
                        (policy & 255u) == (record.raw_arg2 >> 8)) {
                        gate = c3_cis_procedure_request(&procedure,
                            (uint16_t)(record.raw_arg2 >> 8), &request,
                            (policy & (1u << 24)) != 0u,
                            ((policy >> 8) & 65535u) * 1250u,
                            record.event_counter, record.observed_us);
                        if (gate == C3_CIS_OK) {
                            gate = c3_cis_procedure_host_decide(&procedure,
                                procedure.generation, true, false,
                                record.event_counter, record.observed_us);
                        }
                    }
                    ESP_LOGI(TAG, "procedure observation result=%u phase=%u backend_ready=0 event=%u",
                        (unsigned)gate, (unsigned)procedure.phase,
                        (unsigned)record.event_counter);
#endif
                    ESP_LOGI(TAG,
                             "LL_CIS_REQ CIG=%u CIS=%u PHY(c2p/p2c)=0x%02x/0x%02x "
                             "SDU(c2p/p2c)=%u/%u interval=%" PRIu32 "/%" PRIu32 "us",
                             request.cig_id, request.cis_id,
                             request.phy_c_to_p, request.phy_p_to_c,
                             request.max_sdu_c_to_p, request.max_sdu_p_to_c,
                             request.sdu_interval_c_to_p, request.sdu_interval_p_to_c);
                    ESP_LOGI(TAG,
                             "LL_CIS_REQ maxPDU=%u/%u NSE=%u sub=%" PRIu32
                             "us BN=%u/%u FT=%u/%u ISOinterval=%u "
                             "offset=%" PRIu32 "..%" PRIu32 "us event=%u framed=%u mode=%u profile=%u",
                             request.max_pdu_c_to_p, request.max_pdu_p_to_c,
                             request.nse, request.sub_interval_us,
                             request.bn_c_to_p, request.bn_p_to_c,
                             request.ft_c_to_p, request.ft_p_to_c,
                             request.iso_interval, request.cis_offset_min_us,
                             request.cis_offset_max_us, request.conn_event_count,
                             request.framed, request.framing_mode, profile_result);
                } else {
                    ESP_LOGW(TAG, "LL_CIS_REQ decode failed result=%u",
                             (unsigned)parse_result);
                }
            }
#if CONFIG_C3_CIS_RE_PROCEDURE_OBSERVER
            if (record.opcode == 0x21u && record.copied_length == record.pdu_length &&
                (record.flags & C3_LLCP_TRACE_FLAG_SYNTHETIC) == 0u) {
                c3_cis_result_t result = c3_cis_procedure_indication(&procedure,
                    (uint16_t)(record.raw_arg2 >> 8), &record.pdu[1],
                    record.copied_length - 1u, record.event_counter, record.observed_us);
                ESP_LOGI(TAG, "indication observation result=%u phase=%u (no radio acceptance)",
                    (unsigned)result, (unsigned)procedure.phase);
            }
#endif
            ESP_LOGI(TAG, "trace task minimum free stack=%u bytes",
                     (unsigned)uxTaskGetStackHighWaterMark(NULL));
        }
        uint32_t dropped = c3_llcp_trace_dropped();
        if (dropped != reported_dropped) {
            ESP_LOGW(TAG, "trace records dropped=%" PRIu32, dropped);
            reported_dropped = dropped;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void c3_llcp_trace_task_start(void)
{
#if CONFIG_C3_CIS_RE_LLCP_TRACE_SELFTEST
    /* Baseline calls this before starting the NimBLE host/advertising.
     * No ACL producer exists yet. Fixture matches the host parser test. */
    static const uint8_t request[36] = {
        0x1f, 0x02, 0x03, 0x02, 0x02, 0x28, 0x00, 0x00, 0x00,
        0x10, 0x27, 0x00, 0x10, 0x27, 0x00, 0x28, 0x00,
        0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x01,
        0x01, 0x08, 0x00, 0xe8, 0x03, 0x00, 0xdc, 0x05,
        0x00, 0x34, 0x12
    };
    trace_push(0u, request, sizeof(request), C3_LLCP_TRACE_FLAG_SYNTHETIC,
               0u, 0u);
#endif
    if (xTaskCreateStatic(trace_task, "c3_llcp_trace",
                          /* ESP-IDF specifies task stack depth in bytes. */
                          sizeof(s_trace_task_stack),
                          NULL, tskIDLE_PRIORITY + 1, s_trace_task_stack,
                          &s_trace_task_tcb) == NULL) {
        ESP_LOGE(TAG, "failed to create static trace task");
    }
}

#endif /* CONFIG_C3_CIS_RE_LLCP_WRAP */
