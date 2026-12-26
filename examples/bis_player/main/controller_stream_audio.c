#include "controller_stream_audio.h"
#if C3_SAMPLE_CONTROLLER_AUDIO
#include "controller_audio_pair.h"
#include "c3_acl_controller_noop.h"
#include "c3_acl_controller_preflight.h"
#include "c3_acl_controller_rx.h"
#include "c3_bis_plan.h"
#include "c3_bis_timing.h"
#include "c3_bt_probe.h"
#include "c3_lc3_stereo.h"
#include "c3_bis_pcm_output.h"
#if C3_CIS_RE_RT_SCHED
#include "c3_rt_sched.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <stdatomic.h>
#include <string.h>
#include <inttypes.h>
#ifndef C3_SAMPLE_AUDIO_VERBOSE_LOG
#define C3_SAMPLE_AUDIO_VERBOSE_LOG 0
#endif
#define INPUTS 16u
static struct { uint64_t counter;uint8_t bis,length,data[CONTROLLER_PAIR_MAX_BYTES]; } inputs[INPUTS];
static atomic_uint head,tail;
static atomic_bool fault,start_allowed,audio_stopped;
static StaticTask_t tcb;
static StackType_t stack[2560/sizeof(StackType_t)];
static c3_lc3_stereo_t codec;
static controller_pair_window_t window;
static controller_pair_t pair;
static c3_bis_timing_t stream_timing;
static unsigned stream_frame_bytes;
static bool used;
static atomic_uint stat_frames,stat_valid[2],stat_plc[2],stat_stale,stat_future,stat_dropped,stat_errors,stat_avg_dec,stat_max_dec;
#define PLC_BURST_SLOTS 16u
typedef struct {
    uint32_t rmiss[2],late[2];
    uint32_t prog,wclose,aclose,astreak,fail;
    uint32_t acl_acc,adv_acc,skips,cancels;
    uint32_t acl_ends,acl_air_last,acl_node_last;
    uint32_t d_ins_ref,d_plate,d_plate_bar,d_hold,d_cut_ret,d_cut_zero,d_ov;
    uint8_t planned;
} plc_diag_snap_t;
typedef struct {
    uint32_t start_ms,end_ms,start_frame;
    uint16_t len,ch0,ch1,both_lost,max_dec_us;
    uint32_t hw_u,sw_u;
    uint16_t d_rmiss0,d_rmiss1,d_late0,d_late1;
    uint16_t d_prog,d_wclose,d_aclose,d_astreak,d_fail;
    uint16_t d_acl_acc,d_adv_acc,d_skips;
    uint16_t d_ins_ref,d_plate,d_plate_bar,d_hold,d_cut_ret,d_cut_zero,d_ov;
    uint32_t acl_air_last,acl_node_last;
    uint8_t planned;
} plc_burst_t;
static plc_burst_t plc_bursts[PLC_BURST_SLOTS];
static atomic_uint plc_burst_head,plc_burst_tail,stat_plc_streak_max;
static uint16_t sat_delta16(uint32_t cur,uint32_t prev)
{
    uint32_t d=cur-prev;
    return (uint16_t)(d>65535u?65535u:d);
}
static void capture_diag_snap(plc_diag_snap_t *s)
{
    memset(s,0,sizeof(*s));
    uint32_t pdiag[9]={0};
    c3_acl_controller_preflight_get_standalone_diag(pdiag);
    s->prog=pdiag[0];
    s->wclose=pdiag[2];
    s->aclose=pdiag[4];
    s->astreak=pdiag[6];
    s->fail=pdiag[7];
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
    uint32_t rmiss[2]={0},rdiag[6]={0},ndiag[6]={0};
    c3_acl_controller_rx_get_stats(NULL,NULL,rmiss,NULL);
    c3_acl_controller_rx_get_diag(rdiag);
    c3_acl_controller_noop_get_diag(ndiag);
    s->rmiss[0]=rmiss[0];
    s->rmiss[1]=rmiss[1];
    s->late[0]=rdiag[2];
    s->late[1]=rdiag[3];
    s->planned=(uint8_t)((ndiag[1]>>16)&0xffu);
#endif
#if C3_CIS_RE_RT_SCHED
    const c3_rt_sched_t *rt=c3_rt_sched_state();
    s->skips=rt->skips;
    s->cancels=rt->cancels;
    s->acl_acc=rt->accepted[C3_RT_ACL];
    s->adv_acc=rt->accepted[C3_RT_ADV];
    c3_rt_sched_air_diag_t ad;
    c3_rt_sched_get_air_diag(&ad,false);
    s->acl_ends=ad.acl_ends;
    s->acl_air_last=ad.acl_air_last_hus;
    s->acl_node_last=ad.acl_node_dur_last_hus;
    c3_rt_sched_drop_diag_t dd;
    c3_rt_sched_get_drop_diag(&dd,false);
    s->d_ins_ref=dd.bis_ins_refuse_early+dd.bis_ins_refuse_retained+
        dd.bis_ins_refuse_curr+dd.bis_ins_refuse_wait;
    s->d_plate=dd.bis_prep_late;
    s->d_plate_bar=dd.bis_prep_late_after_barrier;
    s->d_hold=dd.bis_barrier_holds;
    s->d_cut_ret=dd.cutoff_ret_busy;
    s->d_cut_zero=dd.cutoff_zero;
    s->d_ov=dd.acl_overrun_count;
#endif
}
static void push_plc_burst(uint32_t start_ms,uint32_t end_ms,uint32_t start_frame,
                           uint16_t len,uint16_t ch0,uint16_t ch1,uint16_t both_lost,
                           uint16_t max_dec_us,const plc_diag_snap_t *before)
{
    unsigned prev_max=atomic_load_explicit(&stat_plc_streak_max,memory_order_relaxed);
    if(len>prev_max)atomic_store_explicit(&stat_plc_streak_max,len,memory_order_relaxed);
    unsigned h=atomic_load_explicit(&plc_burst_head,memory_order_relaxed);
    unsigned t=atomic_load_explicit(&plc_burst_tail,memory_order_acquire);
    if(h-t>=PLC_BURST_SLOTS)return;
    uint32_t sw_u=0u;
    c3_bis_pcm_output_get_health(&sw_u,NULL,NULL,NULL);
    plc_diag_snap_t cur;
    capture_diag_snap(&cur);
    plc_bursts[h%PLC_BURST_SLOTS]=(plc_burst_t){
        .start_ms=start_ms,.end_ms=end_ms,.start_frame=start_frame,
        .len=len,.ch0=ch0,.ch1=ch1,.both_lost=both_lost,.max_dec_us=max_dec_us,
        .hw_u=c3_bis_pcm_output_get_hw_underruns(),.sw_u=sw_u,
        .d_rmiss0=sat_delta16(cur.rmiss[0],before->rmiss[0]),
        .d_rmiss1=sat_delta16(cur.rmiss[1],before->rmiss[1]),
        .d_late0=sat_delta16(cur.late[0],before->late[0]),
        .d_late1=sat_delta16(cur.late[1],before->late[1]),
        .d_prog=sat_delta16(cur.prog,before->prog),
        .d_wclose=sat_delta16(cur.wclose,before->wclose),
        .d_aclose=sat_delta16(cur.aclose,before->aclose),
        .d_astreak=sat_delta16(cur.astreak,before->astreak),
        .d_fail=sat_delta16(cur.fail,before->fail),
        .d_acl_acc=sat_delta16(cur.acl_acc,before->acl_acc),
        .d_adv_acc=sat_delta16(cur.adv_acc,before->adv_acc),
        .d_skips=sat_delta16(cur.skips,before->skips),
        .d_ins_ref=sat_delta16(cur.d_ins_ref,before->d_ins_ref),
        .d_plate=sat_delta16(cur.d_plate,before->d_plate),
        .d_plate_bar=sat_delta16(cur.d_plate_bar,before->d_plate_bar),
        .d_hold=sat_delta16(cur.d_hold,before->d_hold),
        .d_cut_ret=sat_delta16(cur.d_cut_ret,before->d_cut_ret),
        .d_cut_zero=sat_delta16(cur.d_cut_zero,before->d_cut_zero),
        .d_ov=sat_delta16(cur.d_ov,before->d_ov),
        .acl_air_last=cur.acl_air_last,
        .acl_node_last=cur.acl_node_last,
        .planned=cur.planned,
    };
    atomic_store_explicit(&plc_burst_head,h+1u,memory_order_release);
}
static bool compute_presentation_hus(uint64_t counter,uint64_t *out_anchor_hus,uint64_t *out_pres_hus)
{
    uint64_t anchor_hus=0u,sync_hus=0u,pres_hus=0u;
    if(!c3_acl_controller_rx_anchor_hus(counter,&anchor_hus))return false;
    if(!c3_bis_timing_references(&stream_timing,anchor_hus,&sync_hus,&pres_hus))return false;
    pres_hus=(pres_hus+2u*(uint64_t)C3_SAMPLE_I2S_EXTRA_DELAY_US)%C3_BIS_SDU_CLOCK_WRAP;
    if(out_anchor_hus)*out_anchor_hus=anchor_hus;
    if(out_pres_hus)*out_pres_hus=pres_hus;
    return true;
}
static bool receive(uint8_t bis,uint64_t counter,const uint8_t *data,unsigned length,void *context)
{
    (void)context;
    if(atomic_load(&fault) || bis<1u || bis>2u || (length && (length!=stream_frame_bytes || !data)))return false;
    unsigned w=atomic_load_explicit(&head,memory_order_relaxed);
    if(w-atomic_load_explicit(&tail,memory_order_acquire)>=INPUTS){atomic_store(&fault,true);return false;}
    unsigned index=w%INPUTS;inputs[index].counter=counter;inputs[index].bis=bis;inputs[index].length=length;
    if(length)memcpy(inputs[index].data,data,length);
    atomic_store_explicit(&head,w+1u,memory_order_release);
    return true;
}
static void drain_inputs(bool count_stale,unsigned *stale,unsigned *future,
                         unsigned *errors,uint64_t *last_offered,bool *have_offered)
{
    unsigned r=atomic_load_explicit(&tail,memory_order_relaxed);
    while(r!=atomic_load_explicit(&head,memory_order_acquire)) {
        unsigned index=r%INPUTS;
        int offered=controller_pair_offer(&window,inputs[index].bis,inputs[index].counter,
            inputs[index].length?inputs[index].data:NULL,inputs[index].length);
        if(offered==-1) {
            if(count_stale)++(*stale);
        } else if(offered==-2) {
            ++(*future);
        } else if(offered==-3) {
            ++(*errors);
            atomic_store(&fault,true);
        } else if(inputs[index].length>0u) {
            *last_offered=inputs[index].counter;
            *have_offered=true;
        }
        atomic_store_explicit(&tail,++r,memory_order_release);
    }
}
static bool queue_pcm(bool timed, uint16_t counter, uint64_t presentation, bool plc)
{
    for (unsigned w = 0; w < 10 && !c3_bis_pcm_output_can_push(); ++w) vTaskDelay(1);
    if (!c3_bis_pcm_output_can_push()) return false;
    size_t bytes = 2u * codec.samples_per_channel * sizeof(codec.pcm[0]);
    return timed ? c3_bis_pcm_output_push_timed(codec.pcm, bytes, counter, presentation, plc)
                 : c3_bis_pcm_output_push(codec.pcm, bytes);
}
static void worker(void *arg)
{
    (void)arg;
    int64_t fallback_next=0,stop_at=0,first_rx_us=0;
    unsigned frames=0,both=0,valid[2]={0},plc[2]={0};
    unsigned stale=0,future=0,dropped=0,errors=0,max_decode_us=0,decode_gt10ms=0;
    uint64_t decode_sum_us=0,last_offered=0,cached_counter=0,cached_anchor_hus=0,cached_pres_hus=0;
    bool have_offered=false,cached_valid=false,start_gate_open=false;
    uint32_t streak_start_ms=0,streak_end_ms=0,streak_start_frame=0;
    uint16_t streak_len=0,streak_ch0=0,streak_ch1=0,streak_both=0,streak_max_dec=0;
    plc_diag_snap_t clean_snap={0};
    capture_diag_snap(&clean_snap);
    for(;;) {
        int64_t now=esp_timer_get_time();
        bool clean=false;
        if(c3_acl_controller_stream_done(&clean) && !stop_at)stop_at=now+15000;
        if(frames==0u && !start_gate_open) {
            unsigned r=atomic_load_explicit(&tail,memory_order_relaxed);
            while(r!=atomic_load_explicit(&head,memory_order_acquire)) {
                if(!first_rx_us)first_rx_us=now;
                atomic_store_explicit(&tail,++r,memory_order_release);
            }
            if(stop_at && now>=stop_at)break;
            if(atomic_load_explicit(&start_allowed,memory_order_acquire) ||
               (first_rx_us && now-first_rx_us>=1000000)) {
                start_gate_open=true;
            } else {
                vTaskDelay(1);
                continue;
            }
        }
        drain_inputs(frames>0u,&stale,&future,&errors,&last_offered,&have_offered);
        now=esp_timer_get_time();
        if(stop_at) {
            unsigned r=atomic_load_explicit(&tail,memory_order_relaxed);
            bool drained=(r==atomic_load_explicit(&head,memory_order_acquire)) && frames>0 && have_offered &&
                (((window.next+(UINT64_C(1)<<39)-last_offered)&CONTROLLER_PAIR_MASK)>0u) &&
                (((window.next+(UINT64_C(1)<<39)-last_offered)&CONTROLLER_PAIR_MASK)<(UINT64_C(1)<<38));
            if(now>=stop_at || drained)break;
        }
        for(unsigned burst=0u;burst<4u;++burst) {
            drain_inputs(frames>0u,&stale,&future,&errors,&last_offered,&have_offered);
            if(!window.active)break;
            const controller_pair_t *slot=&window.slots[window.next%CONTROLLER_PAIR_SLOTS];
            bool both_ready=(slot->counter==window.next && slot->mask==3u);
            if(!cached_valid || cached_counter!=window.next) {
                cached_counter=window.next;
                cached_valid=compute_presentation_hus(cached_counter,&cached_anchor_hus,&cached_pres_hus);
            }
            uint32_t c=0,f=0;
            c3_bt_probe_time_read(&c,&f);
            bool bt_ok=(c<0x10000000u && f<625u);
            uint64_t now_hus=bt_ok?((uint64_t)c*625u+f):0u;
            bool have_timing=bt_ok && cached_valid;
            uint64_t age_hus=have_timing?((now_hus+C3_BIS_SDU_CLOCK_WRAP-cached_anchor_hus)%C3_BIS_SDU_CLOCK_WRAP):0u;
            uint64_t lead_hus=have_timing?((cached_pres_hus+C3_BIS_SDU_CLOCK_WRAP-now_hus)%C3_BIS_SDU_CLOCK_WRAP):0u;
            if(frames==0u) {
                if(have_timing) {
                    bool expired_incomplete=!both_ready &&
                        age_hus>=2u*(uint64_t)(stream_timing.big_sync_delay_us+2000u) &&
                        age_hus<C3_BIS_SDU_CLOCK_WRAP/2u;
                    bool too_late_for_start=C3_SAMPLE_TIMED_START && both_ready &&
                        controller_start_lead_too_late(lead_hus,C3_BIS_SDU_CLOCK_WRAP);
                    if(expired_incomplete || too_late_for_start) {
                        (void)controller_pair_take(&window,&pair);
                        cached_valid=false;
                        continue;
                    }
                }
                if(both_ready && (!C3_SAMPLE_TIMED_START || !have_timing || controller_start_lead_admitted(lead_hus))) {
                    uint8_t mask=controller_pair_take(&window,&pair);
                    uint64_t pres_hus=cached_pres_hus;
                    cached_valid=false;
                    int64_t begin=esp_timer_get_time();
                    uint8_t decoded=c3_lc3_stereo_decode(&codec,
                        (mask&1u)?pair.data[0]:NULL,(mask&1u)?pair.length[0]:0u,
                        (mask&2u)?pair.data[1]:NULL,(mask&2u)?pair.length[1]:0u);
                    unsigned us=(unsigned)(esp_timer_get_time()-begin);
                    decode_sum_us+=us;
                    if(us>max_decode_us)max_decode_us=us;
                    if(us>10000u)++decode_gt10ms;
                    if(decoded!=3u){++errors;atomic_store(&fault,true);}
                    bool still_on_time=true;
                    if(C3_SAMPLE_TIMED_START && have_timing) {
                        c3_bt_probe_time_read(&c,&f);
                        if(c>=0x10000000u || f>=625u)still_on_time=false;
                        else {
                            uint64_t now2=(uint64_t)c*625u+f;
                            uint64_t lead_after=(pres_hus+C3_BIS_SDU_CLOCK_WRAP-now2)%C3_BIS_SDU_CLOCK_WRAP;
                            if(!controller_start_post_decode_on_time(lead_after,C3_BIS_SDU_CLOCK_WRAP))
                                still_on_time=false;
                        }
                    }
                    if(!still_on_time)continue;
                    bool pushed=queue_pcm(have_timing,(uint16_t)pair.counter,pres_hus,mask!=3u);
                    if(!pushed)++dropped;
                    for(unsigned ch=0u;ch<2u;++ch)if(mask&(1u<<ch))++valid[ch];else ++plc[ch];
                    if(mask==3u)++both;
                    ++frames;
                    atomic_store_explicit(&stat_frames,frames,memory_order_relaxed);
                    atomic_store_explicit(&stat_valid[0],valid[0],memory_order_relaxed);
                    atomic_store_explicit(&stat_valid[1],valid[1],memory_order_relaxed);
                    atomic_store_explicit(&stat_plc[0],plc[0],memory_order_relaxed);
                    atomic_store_explicit(&stat_plc[1],plc[1],memory_order_relaxed);
                    atomic_store_explicit(&stat_dropped,dropped,memory_order_relaxed);
                    atomic_store_explicit(&stat_avg_dec,us,memory_order_relaxed);
                    atomic_store_explicit(&stat_max_dec,max_decode_us,memory_order_relaxed);
                    fallback_next=esp_timer_get_time()+12000;
                    continue;
                }
                break;
            }
            bool deadline_passed=have_timing &&
                age_hus>=2u*(uint64_t)(stream_timing.big_sync_delay_us+2000u) &&
                age_hus<C3_BIS_SDU_CLOCK_WRAP/2u;
            now=esp_timer_get_time();
            if(both_ready || deadline_passed || (!have_timing && now>=fallback_next)) {
                uint8_t mask=controller_pair_take(&window,&pair);
                uint64_t pres_hus=cached_pres_hus;
                cached_valid=false;
                int64_t begin=esp_timer_get_time();
                uint8_t decoded=c3_lc3_stereo_decode(&codec,
                    (mask&1u)?pair.data[0]:NULL,(mask&1u)?pair.length[0]:0u,
                    (mask&2u)?pair.data[1]:NULL,(mask&2u)?pair.length[1]:0u);
                unsigned us=(unsigned)(esp_timer_get_time()-begin);
                decode_sum_us+=us;
                if(us>max_decode_us)max_decode_us=us;
                if(us>10000u)++decode_gt10ms;
                if(decoded!=3u){++errors;atomic_store(&fault,true);}
                bool pushed=queue_pcm(have_timing,(uint16_t)pair.counter,pres_hus,mask!=3u);
                if(!pushed)++dropped;
                for(unsigned ch=0u;ch<2u;++ch)if(mask&(1u<<ch))++valid[ch];else ++plc[ch];
                if(mask==3u) {
                    ++both;
                    if(streak_len>0u) {
                        push_plc_burst(streak_start_ms,streak_end_ms,streak_start_frame,
                            streak_len,streak_ch0,streak_ch1,streak_both,streak_max_dec,&clean_snap);
                        streak_len=streak_ch0=streak_ch1=streak_both=streak_max_dec=0u;
                    }
                    capture_diag_snap(&clean_snap);
                } else {
                    uint32_t now_ms=(uint32_t)(esp_timer_get_time()/1000);
                    if(streak_len==0u) {
                        streak_start_ms=now_ms;
                        streak_start_frame=frames;
                    }
                    streak_end_ms=now_ms;
                    ++streak_len;
                    if(!(mask&1u))++streak_ch0;
                    if(!(mask&2u))++streak_ch1;
                    if(mask==0u)++streak_both;
                    if(us>streak_max_dec)streak_max_dec=(uint16_t)(us>65535u?65535u:us);
                    if(streak_len>=100u) {
                        push_plc_burst(streak_start_ms,streak_end_ms,streak_start_frame,
                            streak_len,streak_ch0,streak_ch1,streak_both,streak_max_dec,&clean_snap);
                        streak_len=streak_ch0=streak_ch1=streak_both=streak_max_dec=0u;
                        capture_diag_snap(&clean_snap);
                    }
                }
                ++frames;
                atomic_store_explicit(&stat_frames,frames,memory_order_relaxed);
                atomic_store_explicit(&stat_valid[0],valid[0],memory_order_relaxed);
                atomic_store_explicit(&stat_valid[1],valid[1],memory_order_relaxed);
                atomic_store_explicit(&stat_plc[0],plc[0],memory_order_relaxed);
                atomic_store_explicit(&stat_plc[1],plc[1],memory_order_relaxed);
                atomic_store_explicit(&stat_stale,stale,memory_order_relaxed);
                atomic_store_explicit(&stat_future,future,memory_order_relaxed);
                atomic_store_explicit(&stat_dropped,dropped,memory_order_relaxed);
                atomic_store_explicit(&stat_errors,errors,memory_order_relaxed);
                atomic_store_explicit(&stat_avg_dec,(unsigned)(decode_sum_us/frames),memory_order_relaxed);
                atomic_store_explicit(&stat_max_dec,max_decode_us,memory_order_relaxed);
                fallback_next=esp_timer_get_time()+12000;
                if(frames%100u==0u) {
#if C3_CIS_RE_I2S_STREAM_FRACTIONAL
                    int32_t ppm=0;
                    if(c3_acl_controller_rx_clock_ppm(&ppm))
                        (void)c3_bis_pcm_output_set_rate_ppm(ppm);
#endif
                    if(frames%500u==0u) {
                        unsigned avg_decode_us=(unsigned)(decode_sum_us/frames);
                        ESP_LOGI("acl_stereo_audio","frames=%u paired=%u valid=%u/%u PLC=%u/%u stale=%u future=%u output_drop=%u errors=%u max_decode_us=%u avg_decode_us=%u gt10ms=%u",
                            frames,both,valid[0],valid[1],plc[0],plc[1],stale,future,dropped,errors,max_decode_us,avg_decode_us,decode_gt10ms);
                    }
#if C3_SAMPLE_AUDIO_VERBOSE_LOG
                    c3_bis_pcm_output_log_progress();
#endif
                }
                continue;
            }
            break;
        }
        vTaskDelay(1);
    }
    esp_err_t output=c3_bis_pcm_output_end();
    c3_bis_pcm_output_log_summary();
    esp_audio_err_t decoder=c3_lc3_stereo_close(&codec);
    unsigned avg_decode_us=frames?(unsigned)(decode_sum_us/frames):0u;
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
    ESP_LOGW("acl_stereo_audio","stopped frames=%u paired=%u valid=%u/%u PLC=%u/%u output_drop=%u errors=%u output_rc=%d codec_rc=%d free_stack=%u avg_decode_us=%u max_decode_us=%u gt10ms=%u",
        frames,both,valid[0],valid[1],plc[0],plc[1],dropped,errors,output,decoder,(unsigned)uxTaskGetStackHighWaterMark(NULL),avg_decode_us,max_decode_us,decode_gt10ms);
#else
    ESP_LOGI("acl_stereo_audio","stopped frames=%u paired=%u valid=%u/%u PLC=%u/%u output_drop=%u errors=%u output_rc=%d codec_rc=%d free_stack=%u avg_decode_us=%u max_decode_us=%u gt10ms=%u",
        frames,both,valid[0],valid[1],plc[0],plc[1],dropped,errors,output,decoder,(unsigned)uxTaskGetStackHighWaterMark(NULL),avg_decode_us,max_decode_us,decode_gt10ms);
#endif
    atomic_store_explicit(&audio_stopped,true,memory_order_release);
    for(;;)vTaskSuspend(NULL);
}
void controller_stream_audio_allow_start(void)
{
    atomic_store_explicit(&start_allowed,true,memory_order_release);
}
bool controller_stream_audio_is_stopped(void)
{
    return atomic_load_explicit(&audio_stopped,memory_order_acquire);
}
void controller_stream_audio_get_stats(uint32_t *frames,uint32_t valid[2],
    uint32_t plc[2],uint32_t *dropped,uint32_t *avg_dec_us,uint32_t *max_dec_us)
{
    if(frames)*frames=atomic_load_explicit(&stat_frames,memory_order_relaxed);
    if(valid){
        valid[0]=atomic_load_explicit(&stat_valid[0],memory_order_relaxed);
        valid[1]=atomic_load_explicit(&stat_valid[1],memory_order_relaxed);
    }
    if(plc){
        plc[0]=atomic_load_explicit(&stat_plc[0],memory_order_relaxed);
        plc[1]=atomic_load_explicit(&stat_plc[1],memory_order_relaxed);
    }
    if(dropped)*dropped=atomic_load_explicit(&stat_dropped,memory_order_relaxed);
    if(avg_dec_us)*avg_dec_us=atomic_load_explicit(&stat_avg_dec,memory_order_relaxed);
    if(max_dec_us)*max_dec_us=atomic_load_explicit(&stat_max_dec,memory_order_relaxed);
}
void controller_stream_audio_poll_health(void)
{
    c3_bis_pcm_output_check_health();
#if C3_CIS_RE_ACL_STREAM_SECONDS == 0
    unsigned bt=atomic_load_explicit(&plc_burst_tail,memory_order_relaxed);
    unsigned bh=atomic_load_explicit(&plc_burst_head,memory_order_acquire);
    while(bt!=bh) {
        const plc_burst_t *b=&plc_bursts[bt%PLC_BURST_SLOTS];
        ESP_LOGW("acl_stereo_audio",
            "PLC_BURST t=%" PRIu32 "..%" PRIu32 "ms f=%" PRIu32 " len=%u ch=%u/%u both=%u dec=%uus hw_u=%" PRIu32 " sw_u=%" PRIu32
            " rf=%u/%u late=%u/%u prog=%u wc=%u ac=%u as=%u fail=%u plan=%02x acl=%u adv=%u sk=%u air=%" PRIu32 "/%" PRIu32
            " iref=%u pl=%u(%u) hd=%u cr=%u cz=%u ov=%u",
            b->start_ms,b->end_ms,b->start_frame,(unsigned)b->len,(unsigned)b->ch0,
            (unsigned)b->ch1,(unsigned)b->both_lost,(unsigned)b->max_dec_us,b->hw_u,b->sw_u,
            (unsigned)b->d_rmiss0,(unsigned)b->d_rmiss1,(unsigned)b->d_late0,(unsigned)b->d_late1,
            (unsigned)b->d_prog,(unsigned)b->d_wclose,(unsigned)b->d_aclose,(unsigned)b->d_astreak,
            (unsigned)b->d_fail,(unsigned)b->planned,(unsigned)b->d_acl_acc,(unsigned)b->d_adv_acc,
            (unsigned)b->d_skips,b->acl_air_last,b->acl_node_last,
            (unsigned)b->d_ins_ref,(unsigned)b->d_plate,(unsigned)b->d_plate_bar,
            (unsigned)b->d_hold,(unsigned)b->d_cut_ret,(unsigned)b->d_cut_zero,(unsigned)b->d_ov);
        atomic_store_explicit(&plc_burst_tail,++bt,memory_order_release);
    }
    static uint32_t last_checked_frames,last_warn_frames,last_plc[2];
    uint32_t frames=atomic_load_explicit(&stat_frames,memory_order_relaxed);
    if(frames<last_checked_frames+500u)return;
    last_checked_frames=frames-(frames%500u);
    uint32_t plc0=atomic_load_explicit(&stat_plc[0],memory_order_relaxed);
    uint32_t plc1=atomic_load_explicit(&stat_plc[1],memory_order_relaxed);
    uint32_t d0=plc0-last_plc[0],d1=plc1-last_plc[1];
    last_plc[0]=plc0;last_plc[1]=plc1;
    uint32_t stale=atomic_load_explicit(&stat_stale,memory_order_relaxed);
    uint32_t future=atomic_load_explicit(&stat_future,memory_order_relaxed);
    uint32_t dropped=atomic_load_explicit(&stat_dropped,memory_order_relaxed);
    uint32_t errors=atomic_load_explicit(&stat_errors,memory_order_relaxed);
    uint32_t avg_dec=atomic_load_explicit(&stat_avg_dec,memory_order_relaxed);
    uint32_t max_dec=atomic_load_explicit(&stat_max_dec,memory_order_relaxed);
    if(stale || future || dropped || errors || d0>50u || d1>50u || frames>=last_warn_frames+3000u) {
        last_warn_frames=frames-(frames%3000u);
        int32_t ph_us=0,ph_min=0,ph_max=0;
        uint32_t fw=0u;
        c3_bis_pcm_output_get_health(NULL,NULL,NULL,&fw);
        c3_bis_pcm_output_get_phase(&ph_us,&ph_min,&ph_max,NULL);
        ESP_LOGW("acl_stereo_audio",
            "frames=%" PRIu32 " PLC=%" PRIu32 "/%" PRIu32 " dPLC=%" PRIu32 "/%" PRIu32
            " stale=%" PRIu32 " future=%" PRIu32 " drop=%" PRIu32 " err=%" PRIu32
            " avg_dec=%" PRIu32 " max_dec=%" PRIu32 " ph=%" PRId32 "(%" PRId32 "..%" PRId32 ") fw=%" PRIu32,
            frames,plc0,plc1,d0,d1,stale,future,dropped,errors,avg_dec,max_dec,ph_us,ph_min,ph_max,fw);
        uint32_t b0[6]={0},b1[6]={0};
        c3_acl_controller_rx_get_rmt_rec_stats(b0,b1);
        ESP_LOGW("acl_stereo_audio",
            "RMT_REC b0=st/c1/c2/c3/m/late=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32
            " b1=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32
            " chain_late=%" PRIu32,
            b0[0],b0[1],b0[2],b0[3],b0[4],b0[5],
            b1[0],b1[1],b1[2],b1[3],b1[4],b1[5],
            c3_acl_controller_rx_get_isr_chain_late());
    }
#endif
}
bool controller_stream_audio_begin(unsigned frame_bytes,const c3_bis_timing_t *timing)
{
    if(used || !timing || frame_bytes<20u || frame_bytes>CONTROLLER_PAIR_MAX_BYTES)return false;
    used=true;
    atomic_store_explicit(&stat_frames,0u,memory_order_relaxed);
    atomic_store_explicit(&stat_valid[0],0u,memory_order_relaxed);
    atomic_store_explicit(&stat_valid[1],0u,memory_order_relaxed);
    atomic_store_explicit(&stat_plc[0],0u,memory_order_relaxed);
    atomic_store_explicit(&stat_plc[1],0u,memory_order_relaxed);
    atomic_store_explicit(&stat_stale,0u,memory_order_relaxed);
    atomic_store_explicit(&stat_future,0u,memory_order_relaxed);
    atomic_store_explicit(&stat_dropped,0u,memory_order_relaxed);
    atomic_store_explicit(&stat_errors,0u,memory_order_relaxed);
    atomic_store_explicit(&stat_avg_dec,0u,memory_order_relaxed);
    atomic_store_explicit(&stat_max_dec,0u,memory_order_relaxed);
    atomic_store_explicit(&plc_burst_head,0u,memory_order_relaxed);
    atomic_store_explicit(&plc_burst_tail,0u,memory_order_relaxed);
    atomic_store_explicit(&stat_plc_streak_max,0u,memory_order_relaxed);
    atomic_store_explicit(&audio_stopped,false,memory_order_release);
    atomic_store_explicit(&start_allowed,false,memory_order_release);
    stream_frame_bytes=frame_bytes;
    stream_timing=*timing;
    if(c3_bis_pcm_output_begin(48000u,2u)!=ESP_OK)return false;
    if(c3_lc3_stereo_open(&codec,48000u,stream_frame_bytes)!=ESP_AUDIO_ERR_OK){(void)c3_bis_pcm_output_end();return false;}
    bool bound=c3_acl_controller_stream_bind(receive,NULL);
    if(bound && xTaskCreateStatic(worker,"acl_stereo",sizeof(stack),NULL,configMAX_PRIORITIES-4,stack,&tcb))return true;
    atomic_store(&fault,true);
    (void)c3_bis_pcm_output_end();(void)c3_lc3_stereo_close(&codec);return false;
}
#endif
