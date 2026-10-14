#include "c3_rx_completion_trace.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#define CAPACITY 16u
#define BINS 21u
static DRAM_ATTR c3_rx_completion_record_t s_ring[CAPACITY];
static DRAM_ATTR atomic_uint s_head, s_tail, s_dropped;
typedef struct { uint32_t data, missing, unconfirmed, samples, exit_max;
                 int32_t eof_min, ready_min, data_ready_min, missing_ready_min; } stats_t;
static stats_t s_stats[BINS];
/* Task-owned prefix: ISR still writes only the existing SPSC ring. */
#define PREFIX_CAPACITY 12u
static c3_rx_completion_record_t s_prefix[PREFIX_CAPACITY];
static unsigned s_prefix_count;
typedef struct {
    uint32_t data,missing,eof_only,unconfirmed,bad;
    int32_t data_min,data_max,missing_min,missing_max;
    uint32_t histogram[2][8];
} slot_stats_t;
#define TRACE_SLOTS (C3_CIS_RE_BIG_CONTROL_FOUR_JOBS ? 4u : 3u)
static slot_stats_t s_slots[TRACE_SLOTS];
#if C3_CIS_RE_RX_GROUP_TRIPLE
static uint32_t s_group_masks[8],s_group_bad,s_group_count;
static uint32_t s_group_id;
static uint16_t s_group_counter;
static unsigned s_group_seen,s_group_data;
#endif
/* Bounded diagnostic interval, not controller state. Tasks may report records
 * in either order; an eight-counter prefix accommodates stream priming. */
#define JOIN_CAPACITY 4096u
static uint16_t s_join[JOIN_CAPACITY],s_join_base;
static bool s_join_started;
static uint32_t s_join_outside;
bool c3_rx_completion_trace_reset(void)
{
    /* Task-only, producer quiescent. Refuse to discard undrained callbacks. */
    if (atomic_load_explicit(&s_head,memory_order_acquire) !=
        atomic_load_explicit(&s_tail,memory_order_acquire)) return false;
    s_prefix_count=0;
    memset(s_stats,0,sizeof s_stats);
    memset(s_slots,0,sizeof s_slots);
    memset(s_join,0,sizeof s_join);
    s_join_base=0; s_join_started=false; s_join_outside=0;
#if C3_CIS_RE_RX_GROUP_TRIPLE
    memset(s_group_masks,0,sizeof s_group_masks);
    s_group_bad=s_group_count=s_group_id=0;
    s_group_counter=0; s_group_seen=s_group_data=0;
#endif
    atomic_store_explicit(&s_dropped,0u,memory_order_release);
    return true;
}
enum { JOIN_COMPLETE=1u<<3,JOIN_VALID=1u<<4,JOIN_LOST=1u<<5 };
static uint16_t *join_entry(uint16_t counter)
{
    if(!s_join_started) { s_join_base=(uint16_t)(counter-8u);s_join_started=true; }
    unsigned index=(uint16_t)(counter-s_join_base);
    if(index>=JOIN_CAPACITY) { ++s_join_outside;return NULL; }
    return &s_join[index];
}
void c3_rx_completion_trace_descriptor(uint16_t counter,uint8_t subevent,bool error,bool empty)
{
    if(subevent>=3u)return;
    uint16_t *entry=join_entry(counter);if(!entry)return;
    *entry|=1u<<(6u+subevent);
    if(error)*entry|=1u<<(9u+subevent);
    if(empty)*entry|=1u<<(12u+subevent);
}
void c3_rx_completion_trace_sdu(uint16_t counter,bool valid)
{
    uint16_t *entry=join_entry(counter);if(entry)*entry|=valid?JOIN_VALID:JOIN_LOST;
}
void IRAM_ATTR c3_rx_completion_trace_push(const c3_rx_completion_record_t *r)
{
    unsigned head=atomic_load_explicit(&s_head,memory_order_relaxed);
    unsigned tail=atomic_load_explicit(&s_tail,memory_order_acquire);
    if (head-tail>=CAPACITY) { atomic_store_explicit(&s_dropped,atomic_load_explicit(&s_dropped,memory_order_relaxed)+1u,memory_order_relaxed); return; }
    c3_rx_completion_record_t *d=&s_ring[head&(CAPACITY-1u)];
    d->event=r->event; d->flags=r->flags;
    d->eof_coarse=r->eof_coarse; d->eof_fine=r->eof_fine;
    d->exit_coarse=r->exit_coarse; d->exit_fine=r->exit_fine;
    d->middle_coarse=r->middle_coarse; d->middle_fine=r->middle_fine;
    d->anchor_coarse=r->anchor_coarse; d->anchor_fine=r->anchor_fine;
    d->subevent=r->subevent;
    d->bis_counter=r->bis_counter;
    d->next_coarse=r->next_coarse; d->next_fine=r->next_fine;
    d->next_valid=r->next_valid;
    d->mode_before=r->mode_before; d->mode_after=r->mode_after;
    d->status_before=r->status_before; d->status_after=r->status_after;
    d->hw_valid=r->hw_valid; d->hw_head_before=r->hw_head_before;
    d->hw_next_before=r->hw_next_before; d->hw_head_after=r->hw_head_after;
    d->hw_next_after=r->hw_next_after;
    atomic_store_explicit(&s_head,head+1u,memory_order_release);
}
static int32_t delta(uint32_t ac,uint32_t af,uint32_t bc,uint32_t bf)
{
    uint32_t d=(ac-bc)&0x0fffffffu;
    int32_t ticks=d<0x08000000u?(int32_t)d:(int32_t)d-0x10000000;
    if (ticks < -320 || ticks > 320) return INT32_MIN;
    return ticks*625+(int32_t)af-(int32_t)bf;
}
void c3_rx_completion_trace_drain(void)
{
    unsigned tail=atomic_load_explicit(&s_tail,memory_order_relaxed);
    unsigned head=atomic_load_explicit(&s_head,memory_order_acquire);
    while (tail!=head) {
        const c3_rx_completion_record_t *r=&s_ring[tail&(CAPACITY-1u)];
        if(s_prefix_count<PREFIX_CAPACITY) s_prefix[s_prefix_count++]=*r;
#if C3_CIS_RE_RX_GROUP_TRIPLE
        uint32_t group=r->event?(r->event-1u)/TRACE_SLOTS:UINT32_MAX;
        if(r->subevent==0u) {
            if(s_group_seen)++s_group_bad;
            s_group_id=group;s_group_seen=0;s_group_data=0;
            s_group_counter=(uint16_t)r->bis_counter;
        }
        if(r->subevent<TRACE_SLOTS && group==s_group_id && r->bis_counter==s_group_counter &&
           !(s_group_seen&(1u<<r->subevent))) {
            s_group_seen|=1u<<r->subevent;
            if(r->subevent<3u && (r->flags&5u))s_group_data|=1u<<r->subevent;
            if(s_group_seen==((1u<<TRACE_SLOTS)-1u)) {
                ++s_group_masks[s_group_data];++s_group_count;s_group_seen=0;
                uint16_t *entry=join_entry(s_group_counter);
                if(entry)*entry|=JOIN_COMPLETE|s_group_data;
            }
        } else ++s_group_bad;
#endif
        if(r->subevent<TRACE_SLOTS) {
            slot_stats_t *slot=&s_slots[r->subevent];
            int32_t elapsed=delta(r->eof_coarse,r->eof_fine,r->anchor_coarse,r->anchor_fine);
            bool data=(r->flags&5u)!=0;
            uint32_t *count=data?&slot->data:&slot->missing;
            int32_t *minimum=data?&slot->data_min:&slot->missing_min;
            int32_t *maximum=data?&slot->data_max:&slot->missing_max;
            if(elapsed<0) ++slot->bad;
            else {
                if(!*count||elapsed<*minimum)*minimum=elapsed;
                if(!*count||elapsed>*maximum)*maximum=elapsed;
                unsigned bucket=elapsed<1300?0u:elapsed<1400?1u:elapsed<1500?2u:
                    elapsed<1600?3u:elapsed<1700?4u:elapsed<1800?5u:elapsed<2000?6u:7u;
                ++slot->histogram[data?1:0][bucket];
            }
            ++*count;
            if(!(r->flags&2u))++slot->unconfirmed;
            if((r->flags&4u)&&!(r->flags&1u))++slot->eof_only;
        }
        /* Preserve the original first-to-middle margin analysis. */
        if(r->subevent!=0u) {
            ++tail;atomic_store_explicit(&s_tail,tail,memory_order_release);continue;
        }
        unsigned bin=r->event?(r->event-1u)/100u:BINS-1u;
        if(bin>=BINS)bin=BINS-1u;
        stats_t *s=&s_stats[bin];
        int32_t eof=delta(r->middle_coarse,r->middle_fine,r->eof_coarse,r->eof_fine);
        int32_t ready=delta(r->middle_coarse,r->middle_fine,r->exit_coarse,r->exit_fine);
        int32_t duration=delta(r->exit_coarse,r->exit_fine,r->eof_coarse,r->eof_fine);
        if(r->flags&1u) {
            if(ready!=INT32_MIN && (!s->data || ready<s->data_ready_min)) s->data_ready_min=ready;
            ++s->data;
        } else {
            if(ready!=INT32_MIN && (!s->missing || ready<s->missing_ready_min)) s->missing_ready_min=ready;
            ++s->missing;
        }
        if(!(r->flags&2u))++s->unconfirmed;
        if(eof!=INT32_MIN&&ready!=INT32_MIN&&duration>=0){
            if(!s->samples||eof<s->eof_min)s->eof_min=eof;
            if(!s->samples||ready<s->ready_min)s->ready_min=ready;
            if((uint32_t)duration>s->exit_max)s->exit_max=(uint32_t)duration;
            ++s->samples;
        }
        ++tail;
        atomic_store_explicit(&s_tail,tail,memory_order_release);
    }
}
void c3_rx_completion_trace_log(void)
{
    c3_rx_completion_trace_drain();
    ESP_LOGI("c3_completion","ring dropped=%u",atomic_load_explicit(&s_dropped,memory_order_acquire));
    for(unsigned i=0;i<s_prefix_count;++i) {
        const c3_rx_completion_record_t *r=&s_prefix[i];
        int32_t ready=r->next_valid ? delta(r->next_coarse,r->next_fine,
            r->exit_coarse,r->exit_fine) : INT32_MIN;
        ESP_LOGI("c3_completion","prefix event=%"PRIu32" slot=%"PRIu32
            " flags=%"PRIu32" eof=(%"PRIu32",%"PRIu32") exit=(%"PRIu32",%"PRIu32")"
            " next_valid=%"PRIu32" next=(%"PRIu32",%"PRIu32") ready_hus=%"PRId32,
            r->event,r->subevent,r->flags,r->eof_coarse,r->eof_fine,
            r->exit_coarse,r->exit_fine,r->next_valid,r->next_coarse,r->next_fine,ready);
        ESP_LOGI("c3_completion","transition event=%"PRIu32" valid=%"PRIu32
            " head=%04"PRIx32"->%04"PRIx32" next=%04"PRIx32"->%04"PRIx32,
            r->event,r->hw_valid,r->hw_head_before,r->hw_head_after,
            r->hw_next_before,r->hw_next_after);
        ESP_LOGI("c3_completion","mode event=%"PRIu32" mode=%08"PRIx32"->%08"PRIx32
            " status=%08"PRIx32"->%08"PRIx32,
            r->event,r->mode_before,r->mode_after,r->status_before,r->status_after);
    }
    uint32_t lost_none=0,lost_data=0,lost_unknown=0,valid_none=0,valid_unknown=0;
    uint32_t complete=0,no_sdu=0,conflict=0;
    for(unsigned i=0;i<JOIN_CAPACITY;++i) {
        uint16_t entry=s_join[i];if(!entry)continue;
        bool known=(entry&JOIN_COMPLETE)!=0;
        if(known)++complete;
        if((entry&(JOIN_VALID|JOIN_LOST))==(JOIN_VALID|JOIN_LOST))++conflict;
        if(known && !(entry&(JOIN_VALID|JOIN_LOST)))++no_sdu;
        if(entry&JOIN_LOST) {
            if(!known)++lost_unknown;else if(entry&7u)++lost_data;else ++lost_none;
            ESP_LOGI("c3_completion","loss counter=%u complete=%u data_mask=%u descriptor_mask=%u error_mask=%u empty_mask=%u",
                (uint16_t)(s_join_base+i),known,entry&7u,(entry>>6)&7u,(entry>>9)&7u,(entry>>12)&7u);
            vTaskDelay(1); /* Post-RX diagnostic UART output must let idle run. */
        }
        if(entry&JOIN_VALID) {
            if(!known)++valid_unknown;else if(!(entry&7u))++valid_none;
        }
    }
    ESP_LOGI("c3_completion","join base=%u capacity=%u outside=%"PRIu32
        " complete=%"PRIu32" no_sdu=%"PRIu32" conflict=%"PRIu32
        " lost_none=%"PRIu32" lost_data=%"PRIu32" lost_unknown=%"PRIu32
        " valid_none=%"PRIu32" valid_unknown=%"PRIu32,
        s_join_base,JOIN_CAPACITY,s_join_outside,complete,no_sdu,conflict,
        lost_none,lost_data,lost_unknown,valid_none,valid_unknown);
#if C3_CIS_RE_RX_GROUP_TRIPLE
    ESP_LOGI("c3_completion","groups=%"PRIu32" bad=%"PRIu32" partial=%u masks0..7=%"PRIu32"/%"PRIu32"/%"PRIu32"/%"PRIu32"/%"PRIu32"/%"PRIu32"/%"PRIu32"/%"PRIu32,
        s_group_count,s_group_bad,s_group_seen,s_group_masks[0],s_group_masks[1],
        s_group_masks[2],s_group_masks[3],s_group_masks[4],s_group_masks[5],
        s_group_masks[6],s_group_masks[7]);
#endif
    for(unsigned i=0;i<TRACE_SLOTS;++i) {
        const slot_stats_t *s=&s_slots[i];
        ESP_LOGI("c3_completion","slot=%u data=%"PRIu32" missing=%"PRIu32
            " eof_only=%"PRIu32" unconfirmed=%"PRIu32" bad=%"PRIu32
            " data_eof_hus=%"PRId32"/%"PRId32" missing_eof_hus=%"PRId32"/%"PRId32,
            i,s->data,s->missing,s->eof_only,s->unconfirmed,s->bad,
            s->data_min,s->data_max,s->missing_min,s->missing_max);
        for(unsigned data=0;data<2u;++data)
            ESP_LOGI("c3_completion","slot=%u data=%u bins_hus_1300_1400_1500_1600_1700_1800_2000_plus=%"PRIu32"/%"PRIu32"/%"PRIu32"/%"PRIu32"/%"PRIu32"/%"PRIu32"/%"PRIu32"/%"PRIu32,
                i,data,s->histogram[data][0],s->histogram[data][1],s->histogram[data][2],
                s->histogram[data][3],s->histogram[data][4],s->histogram[data][5],
                s->histogram[data][6],s->histogram[data][7]);
    }
    for(unsigned i=0;i<BINS;++i){
        stats_t *s=&s_stats[i];if(!s->data&&!s->missing)continue;
        ESP_LOGI("c3_completion","events=%u..%u data=%"PRIu32" missing=%"PRIu32
                 " unconfirmed=%"PRIu32" samples=%"PRIu32" middle_eof_min_hus=%"PRId32
                 " middle_exit_min_hus=%"PRId32" native_exit_max_hus=%"PRIu32
                 " data_exit_min_hus=%"PRId32" missing_exit_min_hus=%"PRId32,
                 i*100u+1u,(i+1u)*100u,s->data,s->missing,s->unconfirmed,s->samples,
                 s->eof_min,s->ready_min,s->exit_max,s->data_ready_min,s->missing_ready_min);
    }
}
