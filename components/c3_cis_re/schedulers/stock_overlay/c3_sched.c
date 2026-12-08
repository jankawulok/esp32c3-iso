#include "sdkconfig.h"

#if CONFIG_C3_CIS_RE_SCHED_NOOP_TEST

#include "c3_sched.h"

#include <inttypes.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/task.h"

#define TAG "c3_sched_test"
#define RAW_OBJECT_BYTES 132u
#define RECORD_DEPTH 8u
#if CONFIG_C3_CIS_RE_SCHED_PAIR_TEST
#define EVENT_SLOTS 2u
#define PAIR_SPACING_HUS 3256u /* First-to-third on qualified 814us source. */
#else
#define EVENT_SLOTS 1u
#endif
#if CONFIG_C3_CIS_RE_SCHED_ACL_QUEUE_PROBE
#if !C3_CIS_RE_ACL_IDENTITY_PROBE
#error "ACL queue probe requires ACL identity capture"
#endif
#include "c3_acl_timing.h"
#include "host/ble_gap.h"
#include "c3_start_values.h"
extern uint8_t sch_prog_env[];
static DRAM_ATTR uint32_t s_acl_frame_callback,s_acl_id;
#define EVENT_ATTEMPTS 24u
#else
#define EVENT_ATTEMPTS 3u
#endif
#define EVENT_SPACING_COARSE 80u  /* 25 ms at 625 HUS per coarse tick. */
#define EVENT_DURATION_HUS 625u   /* 312.5 us; raw value from C3 HUS scale. */
#define EVENT_FLAGS_RAW 0x6001u   /* Observed on ACL, advertising and scan. */
#define EVENT_PRIORITY_RAW 5u     /* Observed for the live scan/ACL objects. */
#define WAIT_CALLBACK_MS 500u
#define SCHED_TASK_STACK_BYTES 2048u

enum callback_kind {
    CALLBACK_STARTED = 1,
    CALLBACK_DEFERRED = 2,
};

typedef struct {
    uint32_t attempt;
    uint32_t requested_coarse;
    uint32_t requested_fine;
    uint32_t callback_coarse;
    uint32_t callback_fine;
    uint32_t duration_hus;
    uint32_t remove_result;
    #if CONFIG_C3_CIS_RE_SCHED_ACL_QUEUE_PROBE
    uint32_t queue_callback,queue_context;
    uint8_t queue_count,queue_valid,acl_head;
#if CONFIG_C3_CIS_RE_SCHED_START_VALUES_PROBE
    c3_start_values_t values;
    uint8_t values_valid;
#endif
#endif
    uint8_t kind;
    uint8_t slot;
    uint8_t reserved[2];
} callback_record_t;

static DRAM_ATTR _Alignas(4) uint8_t s_event_object[EVENT_SLOTS][RAW_OBJECT_BYTES];
static DRAM_ATTR callback_record_t s_records[RECORD_DEPTH];
static DRAM_ATTR uint8_t s_record_head;
static DRAM_ATTR uint8_t s_record_tail;
static DRAM_ATTR uint32_t s_record_drops;
static DRAM_ATTR portMUX_TYPE s_record_mux = portMUX_INITIALIZER_UNLOCKED;
static DRAM_ATTR atomic_bool s_link_up;
static DRAM_ATTR atomic_uint s_current_attempt;
static StaticTask_t s_task_tcb;
static StackType_t s_task_stack[SCHED_TASK_STACK_BYTES / sizeof(StackType_t)];
static TaskHandle_t s_task;

/* Raw machine-call shims are based on the observed a0/a1 call boundaries. */
static inline void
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

static inline uint32_t
arbiter_insert_raw(void *candidate)
{
    register uintptr_t a0_value __asm__("a0") = (uintptr_t)candidate;

    __asm__ volatile (
        "call r_sch_arb_insert"
        : "+r" (a0_value)
        :
        : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory"
    );
    return (uint32_t)a0_value;
}

static inline uint32_t
arbiter_remove_active_raw(void *target)
{
    register uintptr_t a0_value __asm__("a0") = (uintptr_t)target;
    register uintptr_t a1_value __asm__("a1") = 1u;

    __asm__ volatile (
        "call r_sch_arb_remove"
        : "+r" (a0_value), "+r" (a1_value)
        :
        : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory"
    );
    return (uint32_t)a0_value;
}

static bool IRAM_ATTR
record_push_isr(const callback_record_t *record)
{
    bool stored = false;
    uint8_t next;

    portENTER_CRITICAL_ISR(&s_record_mux);
    next = (uint8_t)((s_record_head + 1u) % RECORD_DEPTH);
    if (next != s_record_tail) {
        s_records[s_record_head] = *record;
        s_record_head = next;
        stored = true;
    } else {
        ++s_record_drops;
    }
    portEXIT_CRITICAL_ISR(&s_record_mux);
    return stored;
}

static bool
record_pop(callback_record_t *record, uint32_t *drops)
{
    bool available = false;

    portENTER_CRITICAL(&s_record_mux);
    if (s_record_tail != s_record_head) {
        *record = s_records[s_record_tail];
        s_record_tail = (uint8_t)((s_record_tail + 1u) % RECORD_DEPTH);
        available = true;
    }
    *drops = s_record_drops;
    portEXIT_CRITICAL(&s_record_mux);
    return available;
}

static void IRAM_ATTR
event_start_callback(void *object)
{
    callback_record_t record = {0};

    record.attempt = atomic_load_explicit(&s_current_attempt,
                                           memory_order_relaxed);
    record.requested_coarse = *(volatile uint32_t *)((uint8_t *)object + 4u);
    record.requested_fine = *(volatile uint32_t *)((uint8_t *)object + 8u);
    record.duration_hus = *(volatile uint32_t *)((uint8_t *)object + 16u);
    record.slot = object == s_event_object[0] ? 0u : 1u;
    record.kind = CALLBACK_STARTED;
    controller_time_read(&record.callback_coarse, &record.callback_fine);
    #if CONFIG_C3_CIS_RE_SCHED_ACL_QUEUE_PROBE
    /* Qualified queue layout; read before releasing OUR arbiter pointer.
     * Queue ownership is independent from arbiter active ownership. */
    uint8_t consumer=*(volatile const uint8_t *)(sch_prog_env+256u);
    record.queue_count=*(volatile const uint8_t *)(sch_prog_env+258u);
    if(consumer<16u && record.queue_count && record.queue_count<=16u) {
        const volatile uint8_t *head=sch_prog_env+16u*consumer;
        record.queue_valid=head[12];
        record.queue_callback=*(volatile const uint32_t *)(head+4u);
        record.queue_context=*(volatile const uint32_t *)(head+8u);
        record.acl_head=record.queue_valid==1u &&
            record.queue_callback==s_acl_frame_callback && record.queue_context==s_acl_id;
    }
#endif
    #if CONFIG_C3_CIS_RE_SCHED_START_VALUES_PROBE
    record.values_valid=c3_start_values_query(&record.values);
#endif
    record.remove_result = arbiter_remove_active_raw(object);
    (void)record_push_isr(&record);
}

static void IRAM_ATTR
event_deferred_callback(void *object)
{
    callback_record_t record = {0};

    record.attempt = atomic_load_explicit(&s_current_attempt,
                                           memory_order_relaxed);
    record.requested_coarse = *(volatile uint32_t *)((uint8_t *)object + 4u);
    record.requested_fine = *(volatile uint32_t *)((uint8_t *)object + 8u);
    record.duration_hus = *(volatile uint32_t *)((uint8_t *)object + 16u);
    record.slot = object == s_event_object[0] ? 0u : 1u;
    record.kind = CALLBACK_DEFERRED;
    controller_time_read(&record.callback_coarse, &record.callback_fine);
    (void)record_push_isr(&record);
}

static void
store_u16(uint8_t *object, size_t offset, uint16_t value)
{
    memcpy(&object[offset], &value, sizeof(value));
}

static void
store_u32(uint8_t *object, size_t offset, uint32_t value)
{
    memcpy(&object[offset], &value, sizeof(value));
}

static void
event_object_init(unsigned slot, uint32_t coarse, uint32_t fine)
{
    uint8_t *object = s_event_object[slot];
    memset(object, 0, RAW_OBJECT_BYTES);
    store_u32(object, 4u, coarse & 0x0fffffffu);
    store_u32(object, 8u, fine);
    store_u32(object, 16u, EVENT_DURATION_HUS);
    store_u16(object, 20u, EVENT_FLAGS_RAW);
    object[22u] = EVENT_PRIORITY_RAW;
    store_u32(object, 24u, (uint32_t)(uintptr_t)event_start_callback);
    store_u32(object, 32u, (uint32_t)(uintptr_t)event_deferred_callback);
}

static void
drain_records(uint32_t expected_attempt, uint32_t *seen_slots,
              uint32_t *drops,bool *failed)
{
    callback_record_t record;

    while (record_pop(&record, drops)) {
        ESP_LOGI(TAG,
                 "callback slot=%u attempt=%" PRIu32 " kind=%s requested=(%08" PRIx32 ",%03" PRIu32 ") actual=(%08" PRIx32 ",%03" PRIu32 ") dur=%" PRIu32 " remove=%08" PRIx32,
                 record.slot, record.attempt,
                 record.kind == CALLBACK_STARTED ? "start-release" : "deferred",
                 record.requested_coarse, record.requested_fine,
                 record.callback_coarse, record.callback_fine,
                 record.duration_hus, record.remove_result);
        #if CONFIG_C3_CIS_RE_SCHED_ACL_QUEUE_PROBE
        ESP_LOGI(TAG,"queue attempt=%" PRIu32 " slot=%u count=%u valid=%u callback=%08" PRIx32
            " context=%" PRIu32 " ACL_head=%u (not RF-active proof)",record.attempt,record.slot,
            record.queue_count,record.queue_valid,record.queue_callback,record.queue_context,record.acl_head);
#endif
        #if CONFIG_C3_CIS_RE_SCHED_START_VALUES_PROBE
        ESP_LOGI(TAG,"scratch start values valid=%u power=%u antenna7/6=%u/%u ACL_head_before=%u",
            record.values_valid,record.values.power_index,record.values.antenna_bit7,
            record.values.antenna_bit6,record.acl_head);
        if(record.kind==CALLBACK_STARTED && !record.values_valid) *failed=true;
#endif
        if(record.kind!=CALLBACK_STARTED || record.remove_result!=0u || *drops) *failed=true;
        if (record.attempt == expected_attempt) {
            *seen_slots |= 1u << record.slot;
        }
    }
}

#if CONFIG_C3_CIS_RE_SCHED_PAIR_TEST
/* ROM/archive mapper call boundary is qualified in notes/emi_mapping.md.
 * Read-only inventory; no slot allocation or radio-record writes. */
extern uintptr_t *r_plf_funcs_p;
static void radio_identity_inventory(void)
{
    if (!r_plf_funcs_p) return;
    uintptr_t mapper = r_plf_funcs_p[188u / sizeof(uintptr_t)];
    if (!mapper) return;
    register uintptr_t a0_value __asm__("a0") = 0x400u;
    __asm__ volatile("jalr ra, %1, 0" : "+r"(a0_value) : "r"(mapper)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    if (a0_value < 0x3fc80000u || a0_value > 0x3fce0000u - 270u || (a0_value & 1u)) {
        ESP_LOGW(TAG, "radio identity inventory bounds rejected");
        return;
    }
    for (unsigned slot = 0; slot < 3u; ++slot) {
        uintptr_t record = a0_value + slot * 90u;
        uint16_t raw = *(volatile const uint16_t *)(record + 2u);
        ESP_LOGI(TAG, "radio slot=%u address=%08" PRIxPTR " raw2=%04x low5=%u",
                 slot, record, raw, raw & 31u);
    }
}
#endif

static void
scheduler_test_task(void *arg)
{
    (void)arg;
    ESP_LOGI(TAG, "opt-in no-radio scheduler experiment ready");
#if CONFIG_C3_CIS_RE_SCHED_PAIR_TEST
    radio_identity_inventory();
#endif

    while (!atomic_load_explicit(&s_link_up, memory_order_acquire)) {
        vTaskDelay(pdMS_TO_TICKS(100u));
    }
    ESP_LOGI(TAG, "ACL up; allowing two seconds for the link to settle");
    vTaskDelay(pdMS_TO_TICKS(2000u));
#if CONFIG_C3_CIS_RE_SCHED_ACL_QUEUE_PROBE
    /* Probe supports one qualified ACL; find it through read-only captures. */
    bool bound=false;
    unsigned placement_retries=0u;
    for(uint16_t id=0;id<10u && !bound;++id) {
        c3_acl_timing_snapshot_t snapshot;
        if(c3_coex_acl_timing_capture(id,&snapshot)) {
            s_acl_frame_callback=snapshot.frame_callback;s_acl_id=id;bound=true;
        }
    }
    if(!bound) { ESP_LOGE(TAG,"ACL identity unavailable; no objects inserted");vTaskDelete(NULL);return; }
#endif

    for (uint32_t attempt = 1u; attempt <= EVENT_ATTEMPTS; ++attempt) {
        uint32_t coarse;
        uint32_t fine;
        uint32_t requested_coarse;
        uint32_t insert_result;
        uint32_t drops = 0;
        uint32_t seen_slots = 0;
        bool insertion_failed = false;
        bool callback_failed = false;

        if (!atomic_load_explicit(&s_link_up, memory_order_acquire)) {
            ESP_LOGW(TAG, "ACL ended before attempt=%" PRIu32, attempt);
            break;
        }
        atomic_store_explicit(&s_current_attempt, attempt,
                              memory_order_relaxed);
        controller_time_read(&coarse, &fine);
        requested_coarse = (coarse + EVENT_SPACING_COARSE) & 0x0fffffffu;
#if CONFIG_C3_CIS_RE_SCHED_ACL_QUEUE_PROBE
        c3_acl_timing_snapshot_t acl;
        struct ble_gap_conn_desc desc;
        if(!c3_coex_acl_timing_capture((uint16_t)s_acl_id,&acl) ||
           ble_gap_conn_find((uint16_t)s_acl_id,&desc)!=0) {
            ESP_LOGE(TAG,"ACL placement capture failed; no insertion");break;
        }
        /* Place after one concrete ACL reservation, before its next interval.
         * 250us separation does NOT claim RF switching readiness: no radio.
         * Native callback lead can still place our preparation during ACL. */
        uint32_t interval_hus=(uint32_t)desc.conn_itvl*2500u;
        uint32_t offset_hus=acl.duration_hus+500u;
        if(!interval_hus || offset_hus+PAIR_SPACING_HUS+EVENT_DURATION_HUS+500u>=interval_hus) {
            ESP_LOGE(TAG,"ACL interval has no safe pair geometry; no insertion");break;
        }
        uint32_t anchor=acl.scheduled_coarse;
        uint32_t target_fine=acl.scheduled_fine+offset_hus;
        requested_coarse=(anchor+target_fine/625u)&0x0fffffffu;
        fine=target_fine%625u;
        int32_t dc=(int32_t)((requested_coarse-acl.captured_coarse)&0x0fffffffu);
        if(dc&0x08000000)dc-=(int32_t)0x10000000;
        int64_t lead_hus=(int64_t)dc*625+(int32_t)fine-(int32_t)acl.captured_fine;
        if(lead_hus<10000) {
            if(++placement_retries>96u) {
                ESP_LOGE(TAG,"placement retry limit; no insertion");break;
            }
            /* Do not project a later ACL reservation from an old snapshot. */
            ESP_LOGI(TAG,"placement lead too short; retry with fresh snapshot");
            vTaskDelay(pdMS_TO_TICKS(7u));--attempt;continue;
        }
        ESP_LOGI(TAG,"placement attempt=%" PRIu32 " ACL=(%" PRIu32 ",%" PRIu32
            ") duration=%" PRIu32 " separation_hus=500 interval_hus=%" PRIu32,
            attempt,acl.scheduled_coarse,acl.scheduled_fine,acl.duration_hus,interval_hus);
#endif
        /* Prepare all objects before exposing either to the scheduler. */
        for (unsigned slot = 0; slot < EVENT_SLOTS; ++slot) {
            uint32_t offset = 0;
#if CONFIG_C3_CIS_RE_SCHED_PAIR_TEST
            offset = slot * PAIR_SPACING_HUS;
#endif
            uint32_t slot_fine = fine + offset % 625u;
            uint32_t slot_coarse = (requested_coarse + offset / 625u + slot_fine / 625u) & 0x0fffffffu;
            event_object_init(slot, slot_coarse, slot_fine % 625u);
        }
        uint32_t results[EVENT_SLOTS] = {0};
        for (unsigned slot = 0; slot < EVENT_SLOTS; ++slot) {
            insert_result = arbiter_insert_raw(s_event_object[slot]);
            results[slot] = insert_result;
            if (insert_result != 0u) {
                insertion_failed = true;
                break;
            }
        }
        for (unsigned slot = 0; slot < EVENT_SLOTS; ++slot) {
            ESP_LOGI(TAG, "insert slot=%u attempt=%" PRIu32 " duration=%u result=%08" PRIx32,
                     slot, attempt, EVENT_DURATION_HUS, results[slot]);
            if (results[slot] != 0u) break;
        }
        if (insertion_failed) {
            ESP_LOGW(TAG, "insertion rejected; retaining all objects and stopping");
            break;
        }

        for (uint32_t elapsed = 0u; elapsed < WAIT_CALLBACK_MS; elapsed += 10u) {
            vTaskDelay(pdMS_TO_TICKS(10u));
            drain_records(attempt, &seen_slots, &drops,&callback_failed);
            if (seen_slots == (1u << EVENT_SLOTS) - 1u ||
                !atomic_load_explicit(&s_link_up, memory_order_acquire)) {
                break;
            }
        }
        if (callback_failed || seen_slots != (1u << EVENT_SLOTS) - 1u) {
            ESP_LOGE(TAG,
                     "callback missing/deferred/release failure/drop within %u ms; stopping and retaining object",
                     WAIT_CALLBACK_MS);
            break;
        }

        /* Let the ISR callback return before reinitializing its fixed object. */
        vTaskDelay(pdMS_TO_TICKS(20u));
        ESP_LOGI(TAG, "attempt=%" PRIu32 " complete; ring_drops=%" PRIu32,
                 attempt, drops);
        vTaskDelay(pdMS_TO_TICKS(980u));
    }

    ESP_LOGI(TAG, "scheduler experiment finished; ACL remains stock-owned");
    vTaskDelete(NULL);
}

void
c3_sched_test_start(void)
{
    if (s_task == NULL) {
        s_task = xTaskCreateStatic(scheduler_test_task, "c3_sched_test",
                                   sizeof(s_task_stack) / sizeof(s_task_stack[0]),
                                   NULL, tskIDLE_PRIORITY + 1u,
                                   s_task_stack, &s_task_tcb);
        configASSERT(s_task != NULL);
    }
}

void
c3_sched_test_link_up(void)
{
    atomic_store_explicit(&s_link_up, true, memory_order_release);
}

void
c3_sched_test_link_down(void)
{
    atomic_store_explicit(&s_link_up, false, memory_order_release);
}

#else

#include "c3_sched.h"

void c3_sched_test_start(void) { }
void c3_sched_test_link_up(void) { }
void c3_sched_test_link_down(void) { }

#endif
