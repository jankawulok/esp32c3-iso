#include "c3_rx_ring_probe.h"
#include "sdkconfig.h"
#include "c3_dtm_probe.h"
#include "c3_bis_sdu_queue.h"
#if CONFIG_C3_CIS_RE_DTM_DESCRIPTOR_PROBE
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>
#include <inttypes.h>
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "c3_cis_pdu.h"
#include "c3_rx_param_probe.h"
#if C3_CIS_RE_RX_COMPLETION_TRACE
#include "c3_rx_completion_trace.h"
#endif
#if C3_CIS_RE_RX_JOB_CALLBACK
#include "c3_radio_callback_probe.h"
#endif

/* Machine boundaries only: check takes a0=activity index and returns a0;
 * ROM globals hold pointers. See notes/dtm_rx_probe.md. No C layout inferred. */
extern uintptr_t __real_r_lld_rxdesc_check_hack(uintptr_t activity_raw);
extern uint8_t *p_lld_env;
extern uint8_t *lld_test_env;
extern uint8_t *p_ble_util_buf_env;
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && C3_CIS_RE_RX_JOB_CALLBACK
/* Single serialized controller RX producer, normal-task consumer. No raw
 * status bit gets a guessed CRC/MIC label. Independent of payload ring. */
#define RX_OBSERVATION_CAPACITY 64u
typedef struct {
    uint16_t counter, status, radio;
    uint8_t subevent, channel, error, length;
} rx_observation_t;
static DRAM_ATTR rx_observation_t s_observations[RX_OBSERVATION_CAPACITY];
static DRAM_ATTR atomic_uint s_observation_head, s_observation_tail;
static DRAM_ATTR atomic_uint s_observation_dropped;
typedef struct { uint32_t nonempty, error_nonempty, error_empty, empty; } rx_counts_t;
#define OBSERVATION_COPY_COUNT (C3_CIS_RE_BIG_CONTROL_FOUR_JOBS ? 4u : C3_CIS_RE_RX_GROUP_TRIPLE ? 3u : 2u)
static rx_counts_t s_observation_counts[OBSERVATION_COPY_COUNT][37];
static uint32_t s_observation_flags[OBSERVATION_COPY_COUNT][16], s_observation_bad;
/* Task-owned compact per-channel error evidence, not an inferred bit meaning. */
static uint16_t s_observation_error_mask[OBSERVATION_COPY_COUNT][37];
static uint16_t s_observation_first_error[OBSERVATION_COPY_COUNT][37];
static uint16_t s_observation_good_radio[OBSERVATION_COPY_COUNT][37];
static uint16_t s_observation_error_radio[OBSERVATION_COPY_COUNT][37];
static uint32_t s_observation_channel_mismatch[OBSERVATION_COPY_COUNT];
/* Bounded task-only statistics. Freeze after one million samples to keep the
 * signed sum safe even during indefinite playback; empty PDUs are excluded. */
typedef struct { uint32_t count; int32_t sum; int16_t min, max; } radio_stats_t;
static const uint8_t s_radio_channels[] = {0u, 11u, 25u, 31u};
static radio_stats_t s_radio_stats[OBSERVATION_COPY_COUNT][4][2];

static void IRAM_ATTR observation_push(const c3_radio_packet_metadata_t *m,
                                       uint16_t status, uint16_t header_length, uint16_t radio)
{
    unsigned head = atomic_load_explicit(&s_observation_head, memory_order_relaxed);
    unsigned tail = atomic_load_explicit(&s_observation_tail, memory_order_acquire);
    if (head - tail >= RX_OBSERVATION_CAPACITY) {
        unsigned dropped = atomic_load_explicit(&s_observation_dropped, memory_order_relaxed);
        atomic_store_explicit(&s_observation_dropped, dropped + 1u, memory_order_release);
        return;
    }
    s_observations[head % RX_OBSERVATION_CAPACITY] = (rx_observation_t){
        .counter=m->bis_counter, .status=status, .radio=radio, .subevent=m->subevent, .channel=m->channel,
        .error=status & 15u, .length=header_length >> 8};
    atomic_store_explicit(&s_observation_head, head + 1u, memory_order_release);
}

static void observation_drain(void)
{
    unsigned tail = atomic_load_explicit(&s_observation_tail, memory_order_relaxed);
    unsigned head = atomic_load_explicit(&s_observation_head, memory_order_acquire);
    while (tail != head) {
        rx_observation_t v = s_observations[tail % RX_OBSERVATION_CAPACITY];
#if C3_CIS_RE_RX_COMPLETION_TRACE
        c3_rx_completion_trace_descriptor(v.counter,v.subevent,v.error!=0,v.length==0);
#endif
        const unsigned second = C3_CIS_RE_RX_ADJACENT_PAIR ? 1u : 2u;
        if ((C3_CIS_RE_RX_GROUP_TRIPLE ? v.subevent>=OBSERVATION_COPY_COUNT :
             (v.subevent != 0u && v.subevent != second)) || v.channel >= 37u) {
            ++s_observation_bad;
        } else {
            unsigned copy = C3_CIS_RE_RX_GROUP_TRIPLE ? v.subevent : (v.subevent == 0u ? 0u : 1u);
            rx_counts_t *counts = &s_observation_counts[copy][v.channel];
            ++s_observation_flags[copy][v.error];
            if (((v.radio>>8)&63u)!=v.channel) ++s_observation_channel_mismatch[copy];
            if (v.length) for (unsigned i=0; i<4u; ++i) {
                if (v.channel != s_radio_channels[i]) continue;
                radio_stats_t *s=&s_radio_stats[copy][i][v.error != 0u];
                if (s->count < 1000000u) {
                    int sample=(int)(v.radio & 255u);
                    if (sample >= 128) sample-=256;
                    if (!s->count || sample<s->min) s->min=sample;
                    if (!s->count || sample>s->max) s->max=sample;
                    s->sum+=sample;
                    ++s->count;
                }
                break;
            }
            if (v.error) {
                if (v.length) {
                    if (!counts->error_nonempty) {
                        s_observation_first_error[copy][v.channel]=v.status;
                        s_observation_error_radio[copy][v.channel]=v.radio;
                    }
                    s_observation_error_mask[copy][v.channel]|=(uint16_t)(1u<<v.error);
                    ++counts->error_nonempty;
                }
                else ++counts->error_empty;
            } else if (v.length) {
                if (!counts->nonempty) s_observation_good_radio[copy][v.channel]=v.radio;
                ++counts->nonempty;
            }
            else ++counts->empty;
        }
        atomic_store_explicit(&s_observation_tail, ++tail, memory_order_release);
    }
}

static void observation_log(void)
{
    observation_drain();
    ESP_LOGI("c3_rx_observe", "records=%u dropped=%u bad=%" PRIu32,
        atomic_load(&s_observation_tail), atomic_load(&s_observation_dropped), s_observation_bad);
    if(C3_CIS_RE_BIG_CONTROL_FOUR_JOBS) ESP_LOGI("c3_rx_observe","selected slots=audio1/2/3/control");
    else if(C3_CIS_RE_RX_GROUP_TRIPLE) ESP_LOGI("c3_rx_observe","selected subevents=1/2/3");
    else ESP_LOGI("c3_rx_observe", "selected subevents=1/%u", C3_CIS_RE_RX_ADJACENT_PAIR ? 2u : 3u);
    for (unsigned copy=0; copy<OBSERVATION_COPY_COUNT; ++copy) {
        const unsigned number=C3_CIS_RE_RX_GROUP_TRIPLE ? copy+1u :
            (copy ? (C3_CIS_RE_RX_ADJACENT_PAIR ? 2u : 3u) : 1u);
        for (unsigned ch=0; ch<37u; ++ch) {
            const rx_counts_t *c = &s_observation_counts[copy][ch];
            if (c->nonempty || c->error_nonempty || c->error_empty || c->empty)
                ESP_LOGI("c3_rx_observe", "copy=%u channel=%u status0_nonempty=%" PRIu32
                    " error_nonempty=%" PRIu32 " error_empty=%" PRIu32 " status0_empty=%" PRIu32
                    " error_mask=%04x first_status=%04x good_radio=%04x error_radio=%04x",
                    number,ch,c->nonempty,c->error_nonempty,c->error_empty,c->empty,
                    s_observation_error_mask[copy][ch],s_observation_first_error[copy][ch],
                    s_observation_good_radio[copy][ch],s_observation_error_radio[copy][ch]);
        }
        for (unsigned flag=0; flag<16u; ++flag)
            if (s_observation_flags[copy][flag])
                ESP_LOGI("c3_rx_observe", "copy=%u raw_error=%x count=%" PRIu32,
                    number,flag,s_observation_flags[copy][flag]);
        ESP_LOGI("c3_rx_observe","copy=%u planned/reported_channel_mismatch=%" PRIu32,
            number,s_observation_channel_mismatch[copy]);
        for (unsigned i=0; i<4u; ++i) for (unsigned error=0; error<2u; ++error) {
            const radio_stats_t *s=&s_radio_stats[copy][i][error];
            if (s->count) ESP_LOGI("c3_rx_observe",
                "radio_stats copy=%u channel=%u error=%u samples=%" PRIu32
                " min=%d max=%d mean=%" PRId32 " capped=%u",
                number,s_radio_channels[i],error,s->count,s->min,s->max,
                s->sum/(int32_t)s->count,s->count==1000000u);
        }
        vTaskDelay(1); /* Post-RX diagnostic batch; allow idle to run. */
    }
}
#endif
static DRAM_ATTR unsigned s_payload_capacity = 64u;
static DRAM_ATTR unsigned s_native_payload_capacity;
extern uintptr_t *r_plf_funcs_p;
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
#define DTM_RECORD_CAPACITY 2u
#elif C3_CIS_RE_RX_GROUP_TRIPLE
/* Three arrivals per event need headroom for the observed15ms task delay.
 * Static eight-entry ring; default payload copy limit is C3_BIS_SDU_BYTES; wire storage also reserves MIC. */
#define DTM_RECORD_CAPACITY 8u
#else
#define DTM_RECORD_CAPACITY 4u
#endif
/* Non-stream diagnostic quota; stream mode drains and reuses these slots. */
static DRAM_ATTR atomic_uint s_head;
static DRAM_ATTR atomic_uint s_tail;
static DRAM_ATTR atomic_uint s_calls;
static DRAM_ATTR atomic_uint s_positive;
static DRAM_ATTR atomic_uint s_stage;
#if C3_CIS_RE_RX_STREAM_PROBE
static DRAM_ATTR atomic_uint s_ring_drops;
static unsigned s_delivered, s_bad_payloads, s_bytes, s_event_gaps, s_duplicates;
static unsigned s_last_event, s_delivered_sn[2], s_delivered_sub[3];
static c3_dtm_payload_fn s_sink;
static void *s_sink_context;
static uint8_t s_sink_bis,s_sink_copy;
uint8_t c3_dtm_probe_current_bis(void){return s_sink_bis;}
uint8_t c3_dtm_probe_current_copy(void){return s_sink_copy;}
#endif
#if CONFIG_C3_CIS_RE_RX_WINDOW_PROBE
static DRAM_ATTR atomic_uint s_empty, s_error;
static DRAM_ATTR atomic_uint s_error_nonempty;
static DRAM_ATTR uint16_t s_error_packet_words[10];
static DRAM_ATTR unsigned s_sequence_kept[2];
static DRAM_ATTR atomic_uint s_sequence_seen[2];
#endif
typedef struct {
    uint16_t bis_counter;
    uint64_t payload_count;
    bool payload_count_valid;
    uint16_t anchor_uncertainty;
    uint32_t anchor_coarse, anchor_fine;
    uint32_t applied_hus;
#if C3_CIS_RE_RX_STREAM_PROBE
    uint32_t coarse, fine;
#endif
    uint32_t descriptor_address;
    uint32_t buffer_address;
    uint16_t words[10];
    uint8_t payload[C3_DTM_WIRE_BYTES];
    uint8_t length;
    uint8_t cursor;
    uint8_t payload_copied;
    uint8_t error_flags_raw;
    uint8_t bis_subevent; /* Component-owned record, not controller ABI. */
    uint8_t bis_index,copy_index,activity;
} dtm_record_t;
static DRAM_ATTR dtm_record_t s_records[DTM_RECORD_CAPACITY];
#if C3_CIS_RE_RX_REQUEST_EVENT_END
static DRAM_ATTR uint32_t s_packet_events[DTM_RECORD_CAPACITY];
#endif

bool IRAM_ATTR c3_dtm_probe_payload_seen(void)
{
    return atomic_load_explicit(&s_head, memory_order_acquire) != 0u;
}

static inline IRAM_ATTR __attribute__((always_inline)) uintptr_t
map_offset(uintptr_t fn, uintptr_t offset)
{
    register uintptr_t a0_value __asm__("a0") = offset;
    __asm__ volatile("jalr ra, %1, 0" : "+r"(a0_value) : "r"(fn)
                     : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
                       "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return a0_value;
}

static inline IRAM_ATTR __attribute__((always_inline)) bool
internal_range(uintptr_t ptr, unsigned size)
{
    return ptr >= UINT32_C(0x3fc80000) &&
           ptr <= UINT32_C(0x3fce0000) - size;
}

unsigned c3_dtm_probe_native_payload_capacity(void) { return s_native_payload_capacity; }

unsigned c3_dtm_probe_prepare_payload_capacity(void)
{
    uintptr_t env = (uintptr_t)p_ble_util_buf_env;
    if (!internal_range(env, 442u)) return 0;
    unsigned size = *(volatile const uint16_t *)(env + 440u);
    if (!size || size > 272u) return 0;
    s_native_payload_capacity = size;
    s_payload_capacity = size < C3_BIS_SDU_BYTES ? size : C3_BIS_SDU_BYTES;
    ESP_LOGI("c3_dtm_probe", "native RX pool size=%u fixed copy limit=%u", size, s_payload_capacity);
    return s_payload_capacity;
}

unsigned c3_dtm_probe_prepare_encrypted_wire_capacity(void)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return 0;
    if(!c3_dtm_probe_prepare_payload_capacity() || s_native_payload_capacity<C3_DTM_WIRE_BYTES)
        return 0;
    s_payload_capacity=C3_DTM_WIRE_BYTES;
    return s_payload_capacity;
}

IRAM_ATTR uintptr_t
#if CONFIG_C3_CIS_RE_PERIODIC_SYNC_TRACE
c3_dtm_probe_rx_check(uintptr_t activity_raw)
#else
__wrap_r_lld_rxdesc_check_hack(uintptr_t activity_raw)
#endif
{
    atomic_fetch_add_explicit(&s_calls, 1u, memory_order_relaxed);
    uintptr_t consumer_activity = activity_raw;
#if C3_CIS_RE_RX_ACTIVITY_ID_ONLY && !C3_CIS_RE_RX_JOB_CALLBACK
    /* Only the owned DTM fixture's zero-ID consumer is redirected. Native
     * check/free and all other activity consumers keep their original paths. */
    if (activity_raw == 0u && lld_test_env != NULL)
        consumer_activity = c3_rx_param_probe_consumer_activity();
#endif
#if C3_CIS_RE_RX_RING_PROBE
    c3_rx_ring_sample_t ring_before=c3_rx_ring_probe_sample();
#endif
    uintptr_t result = __real_r_lld_rxdesc_check_hack(consumer_activity);
#if C3_CIS_RE_RX_RING_PROBE
    c3_rx_ring_probe_record(0u,consumer_activity,result,ring_before);
#if C3_CIS_RE_RX_RING_RECHECK
    c3_rx_ring_probe_recheck(consumer_activity,result);
#endif
#endif
    unsigned head = atomic_load_explicit(&s_head, memory_order_relaxed);
    bool owned_activity = activity_raw == 0u;
#if C3_CIS_RE_RX_JOB_CALLBACK
    /* Component drain already passes the explicit job identity. Native
     * zero-ID consumers outside it must keep their original check result and
     * must not capture packets using this job's metadata. */
    owned_activity = c3_radio_callback_probe_owns_activity(consumer_activity);
#endif
    if (result == 0u || lld_test_env == NULL || !owned_activity ||
#if !C3_CIS_RE_RX_END_AFTER_CAPTURE
        head >= DTM_RECORD_CAPACITY
#else
        false
#endif
        ) {
        return result;
    }
    atomic_fetch_add_explicit(&s_positive, 1u, memory_order_relaxed);
    atomic_store_explicit(&s_stage, 1u, memory_order_relaxed);
    uintptr_t env = (uintptr_t)p_lld_env;
    if (!internal_range(env, 258u) || r_plf_funcs_p == NULL) {
        return result;
    }
    atomic_store_explicit(&s_stage, 2u, memory_order_relaxed);
    uint8_t cursor = *(volatile uint8_t *)(env + 216u);
    uintptr_t mapper = r_plf_funcs_p[0xbcu / sizeof(uintptr_t)];
    if (cursor >= 10u || mapper == 0u) {
        return result;
    }
#if C3_CIS_RE_RX_JOB_CALLBACK
    c3_radio_callback_probe_claim(cursor, (uint8_t)consumer_activity);
#endif
    atomic_store_explicit(&s_stage, 3u, memory_order_relaxed);
    uintptr_t base = map_offset(mapper, 0x1000u);
    uintptr_t descriptor = base + cursor * 20u;
    if (!internal_range(descriptor, 20u)) {
        return result;
    }
    atomic_store_explicit(&s_stage, 4u, memory_order_relaxed);
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && C3_CIS_RE_RX_JOB_CALLBACK
    c3_radio_packet_metadata_t metadata;
    if (!c3_radio_callback_probe_metadata(consumer_activity, &metadata)) return result;
#endif
#if CONFIG_C3_CIS_RE_RX_WINDOW_PROBE
    uint16_t status = *(volatile const uint16_t *)(descriptor + 2u);
    uint16_t header_length = *(volatile const uint16_t *)(descriptor + 4u);
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && C3_CIS_RE_RX_JOB_CALLBACK
    observation_push(&metadata, status, header_length,
        *(volatile const uint16_t *)(descriptor + 6u));
#endif
    if ((status & 0x000fu) != 0u) {
        atomic_fetch_add_explicit(&s_error, 1u, memory_order_relaxed);
        if ((header_length >> 8) != 0u) {
            unsigned errors = atomic_load_explicit(&s_error_nonempty,
                                                   memory_order_relaxed);
            if (errors == 0u)
                for (unsigned i = 0; i < 10u; ++i)
                    s_error_packet_words[i] = ((volatile const uint16_t *)descriptor)[i];
            atomic_store_explicit(&s_error_nonempty, errors + 1u,
                                  memory_order_release);
        }
        return result;
    }
    if ((header_length >> 8) == 0u) {
        atomic_fetch_add_explicit(&s_empty, 1u, memory_order_relaxed);
        return result;
    }
#if C3_CIS_RE_RX_END_AFTER_CAPTURE && !C3_CIS_RE_RX_STREAM_PROBE
    /* Continue observing guarded metadata after fixed capture storage fills.
     * Stock caller retains descriptor retirement; no hardware ownership change. */
    if (head >= DTM_RECORD_CAPACITY) {
        uint16_t offset = *(volatile const uint16_t *)(descriptor + 18u);
        unsigned length = header_length >> 8;
        if (offset != 0u && length <= s_payload_capacity &&
            internal_range(map_offset(mapper, offset), length))
            c3_rx_param_probe_request_end();
        return result;
    }
#endif
    unsigned sequence = (header_length >> 3) & 1u;
    atomic_fetch_add_explicit(&s_sequence_seen[sequence], 1u, memory_order_relaxed);
    /* Keep two copies per raw SN value, so timeout records and repeated
     * SN0 cannot exhaust the four-payload proof quota before SN1 arrives. */
#if !C3_CIS_RE_RX_STREAM_PROBE
    if (s_sequence_kept[sequence] == 2u) return result;
#endif
#endif
#if C3_CIS_RE_RX_STREAM_PROBE
    /* Bound delivery to events covered by the end-request experiment. */
#if C3_CIS_RE_RX_END_QUOTA > 0
    if (c3_rx_param_probe_event_number() > C3_CIS_RE_RX_END_QUOTA) return result;
#endif
    unsigned tail = atomic_load_explicit(&s_tail, memory_order_acquire);
    if (head - tail >= DTM_RECORD_CAPACITY) {
        uint16_t raw_offset = *(volatile const uint16_t *)(descriptor + 18u);
        unsigned length = header_length >> 8;
        if (raw_offset != 0u && length <= s_payload_capacity &&
            internal_range(map_offset(mapper, raw_offset), length)) {
            c3_rx_param_probe_note_received();
            atomic_fetch_add_explicit(&s_ring_drops, 1u, memory_order_relaxed);
            c3_rx_param_probe_request_end();
        }
        return result;
    }
#endif
    dtm_record_t *sample = &s_records[head % DTM_RECORD_CAPACITY];
    sample->payload_count=0;sample->payload_count_valid=false;sample->bis_index=0;sample->copy_index=0;sample->activity=0;
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
#if C3_CIS_RE_RX_JOB_CALLBACK
    sample->applied_hus = metadata.applied_hus;
    sample->bis_counter = metadata.bis_counter;
    sample->payload_count=metadata.payload_count;
    sample->payload_count_valid=metadata.payload_count_valid;
    sample->bis_subevent = metadata.subevent;
    sample->bis_index=metadata.bis_index;sample->copy_index=metadata.copy_index;sample->activity=metadata.activity;
    sample->anchor_coarse = metadata.anchor_coarse;
    sample->anchor_fine = metadata.anchor_fine;
    sample->anchor_uncertainty = metadata.uncertainty_hus;
#else
    sample->applied_hus = c3_rx_param_probe_bis_correction();
    sample->bis_counter = c3_rx_param_probe_bis_counter();
    sample->bis_subevent = c3_rx_param_probe_bis_subevent();
    c3_rx_param_probe_bis_anchor(&sample->anchor_coarse, &sample->anchor_fine,
                                 &sample->anchor_uncertainty);
#endif
#else
    sample->applied_hus = 0;
    sample->bis_counter = 0;
    sample->bis_subevent = 0;
    sample->anchor_coarse = sample->anchor_fine = sample->anchor_uncertainty = 0;
#endif
    sample->payload_copied = 0u;
    sample->cursor = cursor;
    sample->descriptor_address = descriptor;
    for (unsigned i = 0; i < 10u; ++i) {
        sample->words[i] = ((volatile const uint16_t *)descriptor)[i];
    }
    /* ACL consumer extracts +4 high byte; DTM lengths 17 and 37 confirmed. */
    sample->length = (uint8_t)(sample->words[2] >> 8);
    /* lld_le_pkt_err_set gates on +2 low nibble; names remain unknown. */
    sample->error_flags_raw = (uint8_t)(sample->words[1] & 0x000fu);
    uint16_t raw = sample->words[9];
    if (raw != 0u) {
        uintptr_t buffer = map_offset(mapper, raw);
        sample->buffer_address = buffer;
        if (sample->error_flags_raw == 0u &&
            sample->length != 0u &&
            sample->length <= s_payload_capacity &&
            sample->length <= sizeof(sample->payload) &&
            internal_range(buffer, sample->length)) {
            for (unsigned i = 0; i < sample->length; ++i) {
                sample->payload[i] = ((volatile const uint8_t *)buffer)[i];
            }
            sample->payload_copied = 1u;
        }
    }
#if CONFIG_C3_CIS_RE_RX_WINDOW_PROBE
    if (!sample->payload_copied) return result;
#if !C3_CIS_RE_RX_STREAM_PROBE
    ++s_sequence_kept[sequence];
#endif
#endif
#if C3_CIS_RE_RX_REQUEST_EVENT_END
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && C3_CIS_RE_RX_JOB_CALLBACK
    s_packet_events[head % DTM_RECORD_CAPACITY] = metadata.event;
#else
    s_packet_events[head % DTM_RECORD_CAPACITY] = c3_rx_param_probe_event_number();
#endif
#endif
#if C3_CIS_RE_RX_STREAM_PROBE
    c3_rx_param_probe_time(&sample->coarse, &sample->fine);
#endif
#if C3_CIS_RE_RX_STREAM_PROBE
    c3_rx_param_probe_note_received();
#endif
    atomic_store_explicit(&s_head, head + 1u, memory_order_release);
#if C3_CIS_RE_RX_REQUEST_EVENT_END
#if !C3_CIS_RE_RX_DEADLINE_PROBE || C3_CIS_RE_RX_END_ON_PACKET
    if (sample->payload_copied) c3_rx_param_probe_request_end();
#endif
#endif
    return result;
}

void c3_dtm_probe_set_sink(c3_dtm_payload_fn sink, void *context)
{
#if C3_CIS_RE_RX_STREAM_PROBE
    s_sink = sink;
    s_sink_context = context;
#else
    (void)sink;
    (void)context;
#endif
}

/* Single normal-task consumer. Validate copied bytes before releasing slot. */
#if C3_CIS_RE_DUAL_RECORD_BASE >= 2
static uint32_t s_record8_payloads; /* Normal drain task is the only writer. */
uint32_t c3_dtm_probe_record8_payloads(void){return s_record8_payloads;}
#endif
void c3_dtm_probe_drain(void)
{
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && C3_CIS_RE_RX_JOB_CALLBACK
    observation_drain();
#endif
#if C3_CIS_RE_RX_STREAM_PROBE
    unsigned tail = atomic_load_explicit(&s_tail, memory_order_relaxed);
    unsigned head = atomic_load_explicit(&s_head, memory_order_acquire);
    while (tail != head) {
        const dtm_record_t *sample = &s_records[tail % DTM_RECORD_CAPACITY];
        unsigned event = s_packet_events[tail % DTM_RECORD_CAPACITY];
        unsigned mismatches = 0u;
#if !CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
        unsigned lfsr = 0x1ffu;
        for (unsigned i = 0; i < sample->length; ++i) {
            unsigned expected = 0u;
            for (unsigned bit = 0; bit < 8u; ++bit) {
                expected |= (lfsr & 1u) << bit;
                lfsr = (lfsr >> 1) | (((lfsr ^ (lfsr >> 4)) & 1u) << 8);
            }
            mismatches += sample->payload[i] != expected;
        }
#endif
#if C3_CIS_RE_DUAL_RECORD_BASE >= 2
        if(sample->activity==8u && sample->payload_copied)++s_record8_payloads;
#endif
        ++s_delivered;
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
        if (sample->bis_subevent < 3u) ++s_delivered_sub[sample->bis_subevent];
#endif
        s_bytes += sample->length;
        s_bad_payloads += mismatches != 0u;
        ++s_delivered_sn[(sample->words[2] >> 3) & 1u];
        if (s_last_event != 0u) {
            if (event == s_last_event) ++s_duplicates;
            else if (event > s_last_event + 1u) s_event_gaps += event - s_last_event - 1u;
        }
        s_last_event = event;
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
#if C3_CIS_RE_DUAL_BIS_BACKEND
        if(sample->bis_index==1u)
#endif
        c3_rx_param_probe_observe_timestamp(sample->words, sample->anchor_coarse,
                                            sample->anchor_fine, C3_CIS_RE_DUAL_BIS_BACKEND?sample->copy_index:sample->bis_subevent,
                                            sample->bis_counter, sample->applied_hus);
#endif
        if (s_sink != NULL) {
            s_sink_bis=sample->bis_index;s_sink_copy=sample->copy_index;
            s_sink(sample->payload, sample->length, event, sample->coarse,
                   sample->fine, (uint8_t)sample->words[2], sample->bis_counter,
                   sample->anchor_coarse, sample->anchor_fine,
                   sample->anchor_uncertainty, sample->bis_subevent, s_sink_context);
            s_sink_bis=s_sink_copy=0u;
        }
        atomic_store_explicit(&s_tail, ++tail, memory_order_release);
    }
#endif
}

void c3_dtm_probe_log(void)
{
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST && C3_CIS_RE_RX_JOB_CALLBACK
    observation_log();
#endif
#if CONFIG_C3_CIS_RE_RX_PARAM_PROBE
    extern void c3_rx_param_probe_log(void);
    c3_rx_param_probe_log();
#endif
    ESP_LOGI("c3_dtm_probe", "calls=%u positive=%u stage=%u",
             atomic_load(&s_calls), atomic_load(&s_positive), atomic_load(&s_stage));
#if CONFIG_C3_CIS_RE_RX_WINDOW_PROBE
    ESP_LOGI("c3_dtm_probe", "payload quota observations sn0=%u sn1=%u low_error=%u empty=%u kept=%u/%u",
             atomic_load(&s_sequence_seen[0]), atomic_load(&s_sequence_seen[1]),
             atomic_load(&s_error), atomic_load(&s_empty),
             s_sequence_kept[0], s_sequence_kept[1]);
    unsigned error_nonempty = atomic_load_explicit(&s_error_nonempty,
                                                   memory_order_acquire);
    ESP_LOGI("c3_dtm_probe", "error descriptors with nonzero length=%u",
             error_nonempty);
    if (error_nonempty != 0u)
        ESP_LOG_BUFFER_HEX("c3_dtm_probe", s_error_packet_words,
                           sizeof(s_error_packet_words));
#endif
#if C3_CIS_RE_RX_STREAM_PROBE
    c3_dtm_probe_drain();
#if CONFIG_C3_CIS_RE_BIS_LIVE_RX_TEST
    ESP_LOGI("c3_dtm_probe", "Live BIS: PRBS9 validation disabled; compare copied bytes to Debian HCI. Raw bit3 is not BIS sequence.");
#elif C3_CIS_RE_RX_BIS_PROBE
    ESP_LOGI("c3_dtm_probe", "BIS diagnostic: expected LLID=0 CSSN=0 CSTF=0; sn counters below are raw bit3, not BIS sequence numbers");
#endif
    ESP_LOGI("c3_dtm_probe", "stream subevent deliveries1/2/3=%u/%u/%u",
             s_delivered_sub[0], s_delivered_sub[1], s_delivered_sub[2]);
    ESP_LOGI("c3_dtm_probe", "stream delivered=%u bytes=%u bad_payloads=%u sn=%u/%u ring_drops=%u event_gaps=%u duplicates=%u last_event=%u",
             s_delivered, s_bytes, s_bad_payloads, s_delivered_sn[0], s_delivered_sn[1],
             atomic_load(&s_ring_drops), s_event_gaps, s_duplicates, s_last_event);
    return;
#endif
    unsigned tail = atomic_load_explicit(&s_tail, memory_order_relaxed);
    unsigned head = atomic_load_explicit(&s_head, memory_order_acquire);
    ESP_LOGI("c3_dtm_probe", "captured=%u quota=%u record_bytes=%u",
             head, DTM_RECORD_CAPACITY, (unsigned)sizeof(dtm_record_t));
    while (tail != head) {
        const dtm_record_t *sample = &s_records[tail % DTM_RECORD_CAPACITY];
        ESP_LOGI("c3_dtm_probe", "cursor=%u descriptor=%08" PRIx32
                 " buffer=%08" PRIx32 " length=%u payload_copied=%u error_flags_raw=%02x",
                 sample->cursor, sample->descriptor_address,
                 sample->buffer_address, sample->length, sample->payload_copied,
                 sample->error_flags_raw);
#if C3_CIS_RE_RX_REQUEST_EVENT_END
        ESP_LOGI("c3_dtm_probe", "copied payload event=%" PRIu32,
                 s_packet_events[tail % DTM_RECORD_CAPACITY]);
#endif
        ESP_LOG_BUFFER_HEX("c3_dtm_probe", sample->words, sizeof(sample->words));
        if (sample->payload_copied) {
            ESP_LOG_BUFFER_HEX("c3_dtm_probe", sample->payload, sample->length);
#if CONFIG_C3_CIS_RE_RX_NORMAL_FORMAT_PROBE
            /* Task-only bridge from the copied raw descriptor to the wire
             * parser. Parser success does not establish CRC/MIC validity. */
            uint8_t pdu[2u + sizeof(sample->payload)];
            pdu[0] = (uint8_t)sample->words[2];
            pdu[1] = sample->length;
            for (unsigned i = 0; i < sample->length; ++i)
                pdu[2u + i] = sample->payload[i];
            c3_cis_pdu_view_t view;
            c3_cis_pdu_result_t decoded = c3_cis_pdu_decode(
                pdu, 2u + sample->length, &view);
            if (decoded == C3_CIS_PDU_OK)
                ESP_LOGI("c3_dtm_probe", "CIS header=%02x llid=%u sn=%u nesn=%u cie=%u npi=%u rfu=%02x length=%u validity=unconfirmed",
                         pdu[0], view.llid, view.sn, view.nesn, view.cie,
                         view.npi, view.rfu, view.length);
            else
                ESP_LOGI("c3_dtm_probe", "CIS parser result=%u header=%02x",
                         (unsigned)decoded, pdu[0]);
#endif
            /* Task-only validation against the controlled PRBS9 transmitter. */
            unsigned lfsr = 0x1ffu;
            unsigned mismatches = 0u;
            for (unsigned i = 0; i < sample->length; ++i) {
                unsigned expected = 0u;
                for (unsigned bit = 0; bit < 8u; ++bit) {
                    expected |= (lfsr & 1u) << bit;
                    lfsr = (lfsr >> 1) | (((lfsr ^ (lfsr >> 4)) & 1u) << 8);
                }
                mismatches += sample->payload[i] != expected;
            }
            ESP_LOGI("c3_dtm_probe", "PRBS9 checked_bytes=%u mismatches=%u",
                     sample->length, mismatches);
        }
        atomic_store_explicit(&s_tail, ++tail, memory_order_release);
    }
}
#else
unsigned c3_dtm_probe_native_payload_capacity(void) { return 0; }
unsigned c3_dtm_probe_prepare_payload_capacity(void) { return 0; }
unsigned c3_dtm_probe_prepare_encrypted_wire_capacity(void) { return 0; }
void c3_dtm_probe_set_sink(c3_dtm_payload_fn sink, void *context)
{ (void)sink; (void)context; }
uint8_t c3_dtm_probe_current_bis(void){return 0u;}
uint8_t c3_dtm_probe_current_copy(void){return 0u;}
void c3_dtm_probe_drain(void) {}
void c3_dtm_probe_log(void) {}
bool c3_dtm_probe_payload_seen(void) { return false; }
#endif
