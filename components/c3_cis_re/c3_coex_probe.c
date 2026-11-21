#include "c3_coex_identity.h"
#include "c3_acl_timing.h"
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
#include "c3_acl_epoch.h"
#endif
#include "c3_bt_probe.h"
#include "c3_sync_probe.h"
#include "esp_cpu.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/task.h"
#include "host/ble_gap.h"
#include <stddef.h>

/* ROM getter4001c8f2..920 indexes this ten-pointer table by a0; nonnull
 * environment returns lhu+124. Selector1 records use offset0x400+90*ID.
 * Manager and scheduler offsets are documented in scheduler_layout.md. */
extern uintptr_t lld_con_env[];
extern uintptr_t *r_plf_funcs_p,*r_ip_funcs_p;
extern uint8_t sch_arb_env[], sch_prog_env[],sdk_cfg_priv_opts[],fixed_tx_time[];
static portMUX_TYPE s_snapshot_mux = portMUX_INITIALIZER_UNLOCKED;

bool c3_coex_acl_barrier(uint16_t handle)
{
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle())return false;
    TaskHandle_t controller=xTaskGetHandle("btController");
    if(!controller || controller==xTaskGetCurrentTaskHandle())return false;
    int8_t rssi;
    return ble_gap_conn_rssi(handle,&rssi)==0;
}

static bool internal(uintptr_t address, unsigned size)
{
    return address >= 0x3fc80000u && address <= 0x3fce0000u - size;
}

static uintptr_t map_record(uintptr_t fn, uintptr_t offset)
{
    register uintptr_t av0 __asm__("a0") = offset;
    __asm__ volatile("jalr ra, %1, 0" : "+r"(av0) : "r"(fn)
        : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return av0;
}

static bool capture(uint16_t handle,c3_coex_identity_t *out,c3_acl_timing_snapshot_t *timing)
{
    if (!out) return false;
    *out = (c3_coex_identity_t){0};
    if (handle >= 10u || xPortInIsrContext()) return false;
    c3_coex_identity_t s = {0};
    uint8_t states[20];
    if (!internal((uintptr_t)r_plf_funcs_p, 192u) ||
        !internal((uintptr_t)lld_con_env, 40u) ||
        !internal((uintptr_t)sch_arb_env, 16u) ||
        !internal((uintptr_t)sch_prog_env, 259u)) return false;
    /* Reject an out-of-pool handle BEFORE the native mapper, whose invalid
     * offsets may assert. Re-read manager state inside the coherent snapshot. */
    uint32_t manager;
    unsigned count = c3_sync_probe_manager_snapshot(states, &manager);
    if (!count || count > 10u || handle >= count) return false;
    uintptr_t mapper = r_plf_funcs_p[188u / 4u];
    if (!mapper) return false;
    /* Resolve the immutable backing outside the snapshot critical section.
     * Same qualified native mapping as the receive backend; no record writes. */
    uintptr_t record = map_record(mapper, 0x400u + 90u * handle);
    uintptr_t opts=0;
    if(timing && r_plf_funcs_p[56u/4u]) opts=map_record(r_plf_funcs_p[56u/4u],0);
    portENTER_CRITICAL(&s_snapshot_mux);
    uint32_t begin = esp_cpu_get_cycle_count();
    count = c3_sync_probe_manager_snapshot(states, &s.manager);
    if (count && count <= 10u) {
        s.count = (uint8_t)count;
        s.flags |= C3_COEX_ID_MANAGER;
        for (unsigned i = 0; i < count; ++i) s.states[i] = states[i];
    }
    for (unsigned i = 0; i < 10u; ++i)
        if (((volatile const uintptr_t *)lld_con_env)[i]) s.link_mask |= (uint16_t)(1u << i);
    uintptr_t link = ((volatile const uintptr_t *)lld_con_env)[handle];
    s.link_env = (uint32_t)link;
    if (handle < count && internal(link, 143u) && !(link & 1u)) {
        s.event_counter = *(volatile const uint16_t *)(link + 124u);
        /* con_start+0x88 stores incoming native ID at environment+142. */
        s.link_id = *(volatile const uint8_t *)(link + 142u);
        s.flags |= C3_COEX_ID_LINK;
        if(timing && !(link&3u) && internal(link,144u)) {
            /* ACL start+456..474 copies these exact arbiter words/priority
             * into its32-byte program record. Callback slots follow the
             * qualified arbiter fixture; no native structure is declared. */
            timing->scheduled_coarse=*(volatile const uint32_t *)(link+4u);
            timing->scheduled_fine=*(volatile const uint32_t *)(link+8u);
            timing->duration_hus=*(volatile const uint32_t *)(link+16u);
            timing->priority=*(volatile const uint8_t *)(link+22u);
            timing->start_callback=*(volatile const uint32_t *)(link+24u);
            timing->cancel_callback=*(volatile const uint32_t *)(link+32u);
            timing->state_raw=*(volatile const uint8_t *)(link+143u);
            timing->frame_callback=r_ip_funcs_p[856u/4u];
            if(internal(link,149u) && internal(opts,22u) &&
               internal((uintptr_t)sdk_cfg_priv_opts,52u) &&
               /* Pinned rev3 ROM ELF symbol:3ff1f510,size8, read-only table. */
               (uintptr_t)fixed_tx_time==0x3ff1f510u) {
                timing->minimum_hus=*(volatile const uint32_t *)(link+92u);
                timing->update_callback=r_ip_funcs_p[844u/4u];
                timing->raw136=*(volatile const uint16_t *)(link+136u);
                timing->raw138=*(volatile const uint16_t *)(link+138u);
                timing->raw147=*(volatile const uint8_t *)(link+147u);
                timing->raw148=*(volatile const uint8_t *)(link+148u);
                timing->config21=*(volatile const uint8_t *)(opts+21u);
                timing->private_margin=*(volatile const uint16_t *)(sdk_cfg_priv_opts+50u);
                unsigned index=timing->raw147==3u ? 2u : timing->raw147;
                if(index<4u) {
                    timing->fixed_time=*(volatile const uint16_t *)(fixed_tx_time+2u*index);
                    uint32_t maximum=timing->raw136>timing->raw138 ? timing->raw136 : timing->raw138;
                    uint32_t value=2u*(maximum+150u+timing->fixed_time)+timing->private_margin;
                    timing->eco_formula_hus=value<2500u ? 2500u : value;
                    timing->calculation_valid=true;
                }
            }
            c3_bt_probe_time_read(&timing->captured_coarse,&timing->captured_fine);
        }
    }
    if (handle < count && internal(record, 90u) && !(record & 1u)) {
        s.record = (uint32_t)record;
        s.control = *(volatile const uint16_t *)(record + 0u);
        s.record_id = *(volatile const uint16_t *)(record + 2u);
        /* Ninety-byte records are only halfword aligned. Never issue an
         * unaligned word load to assemble access address/24-bit CRC. */
        s.access_address=*(volatile const uint16_t *)(record+12u) |
            ((uint32_t)*(volatile const uint16_t *)(record+14u)<<16);
        s.crc_init=*(volatile const uint16_t *)(record+16u) |
            ((uint32_t)(*(volatile const uint16_t *)(record+18u)&255u)<<16);
        s.phy = *(volatile const uint16_t *)(record + 4u);
        s.window = *(volatile const uint16_t *)(record + 26u);
        s.flags |= C3_COEX_ID_RECORD;
    }
    s.arbiter_pending = *(volatile const uint32_t *)(sch_arb_env + 0u);
    s.arbiter_active = *(volatile const uint32_t *)(sch_arb_env + 8u);
    s.arbiter_secondary = *(volatile const uint32_t *)(sch_arb_env + 12u);
    s.consumer = *(volatile const uint8_t *)(sch_prog_env + 256u);
    s.producer = *(volatile const uint8_t *)(sch_prog_env + 257u);
    s.outstanding = *(volatile const uint8_t *)(sch_prog_env + 258u);
    if (s.consumer < 16u && s.outstanding && s.outstanding <= 16u) {
        const volatile uint8_t *entry = sch_prog_env + 16u * s.consumer;
        s.head_valid = entry[12];
        s.queue_callback = *(volatile const uint32_t *)(entry + 4u);
        s.queue_context = *(volatile const uint32_t *)(entry + 8u);
    }
    s.capture_cycles = esp_cpu_get_cycle_count() - begin;
    portEXIT_CRITICAL(&s_snapshot_mux);
    *out = s;
    return s.flags == (C3_COEX_ID_MANAGER | C3_COEX_ID_LINK | C3_COEX_ID_RECORD);
}

bool c3_coex_identity_capture(uint16_t handle,c3_coex_identity_t *out)
{ return capture(handle,out,NULL); }
bool c3_coex_acl_timing_capture(uint16_t handle,c3_acl_timing_snapshot_t *out)
{
    if(!out || xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
       !internal((uintptr_t)r_ip_funcs_p,860u))return false;
    c3_acl_timing_snapshot_t s={0};uint8_t flags;
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    uint32_t epoch_before,epoch_after;
    if(!c3_acl_epoch_current(&epoch_before))return false;
#endif
    if(!capture(handle,&s.identity,&s) || !c3_acl_timing_classify(&s,handle,&flags))return false;
#if C3_CIS_RE_ACL_EPOCH_OBSERVE
    if(!c3_acl_epoch_current(&epoch_after) || epoch_before!=epoch_after)return false;
    s.lifecycle_epoch=epoch_after;
#endif
    *out=s;return true;
}

#if C3_CIS_RE_ACL_BACKING_OBSERVER || C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT
#include "c3_backing_observation.h"
#include "c3_activity_guard.h"
#if C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT || C3_CIS_RE_ACL_BACKING_STAGE_PROBE || C3_CIS_RE_ACL_CONTROLLER_STAGE
/* Keep the preview and staged lease on the same qualified record order. */
static const uint8_t acl_backing_ids[7] = {2, 3, 8, 4, 5, 6, 7};
#endif
#if C3_CIS_RE_ACL_BACKING_OBSERVER || C3_CIS_RE_ACL_CONTROLLER_STAGE
static bool backing_scope_owned(void)
{
#if C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE || C3_CIS_RE_ACL_CONTROLLER_STAGE
    return c3_activity_guard_acl_constructor_owned() && c3_activity_guard_acl_radio_ready();
#else
    return c3_activity_guard_acl_probe_owned();
#endif
}
#endif
static bool backing_read(uint16_t handle,const uint8_t *activities,unsigned jobs,
    c3_backing_observation_t *out)
{
    if(!out || !activities || !jobs || jobs>7u)return false;
    c3_backing_observation_t s={0};c3_coex_backing_plan_t plan;
    if(!c3_coex_identity_capture(handle,&s.before) ||
       c3_coex_backing_ordered(&s.before,handle,activities,jobs,&plan)!=C3_COEX_PLAN_OK)return false;
    uintptr_t mapper=r_plf_funcs_p[188u/4u];
    s.source=map_record(mapper,0x400u);
    if(!internal(s.source,90u) || (s.source&1u))return false;
    s.count=(uint8_t)jobs;
    for(unsigned i=0;i<jobs;++i) {
        uintptr_t address=map_record(mapper,0x400u+90u*plan.activity[i]);
        if(!internal(address,90u) || (address&1u))return false;
        s.targets[i].address=address;s.targets[i].activity=plan.activity[i];
    }
    uint8_t states[20];uint32_t manager=0;
    portENTER_CRITICAL(&s_snapshot_mux);
    unsigned count=c3_sync_probe_manager_snapshot(states,&manager);
    bool valid=count==s.before.count && manager==s.before.manager;
    if(valid) {
        s.source_identity=*(volatile const uint16_t *)(s.source+2u);
        for(unsigned i=0;i<jobs;++i) {
            s.targets[i].state=states[s.targets[i].activity];
            s.targets[i].native_identity=*(volatile const uint16_t *)(s.targets[i].address+2u);
        }
    }
    portEXIT_CRITICAL(&s_snapshot_mux);
    uint16_t mask;
    if(!valid || !c3_coex_identity_capture(handle,&s.after) ||
       !c3_backing_observation_validate(&s,handle,activities,jobs,&mask))return false;
    *out=s;return true;
}
#if C3_CIS_RE_ACL_BACKING_OBSERVER || C3_CIS_RE_ACL_CONTROLLER_STAGE
bool c3_coex_backing_observe(uint16_t handle,const uint8_t *activities,unsigned jobs,
    c3_backing_observation_t *out)
{
    return backing_scope_owned() && backing_read(handle,activities,jobs,out) &&
        backing_scope_owned();
}
#endif
#if C3_CIS_RE_ACL_CONTROLLER_PREFLIGHT
bool c3_coex_backing_preview(uint16_t handle,const c3_acl_timing_snapshot_t *timing,
    c3_backing_observation_t *out)
{
    uint32_t before,after;
    if(!timing || !out || xPortInIsrContext() || !xTaskGetCurrentTaskHandle() ||
       !c3_acl_epoch_current(&before) || before!=timing->lifecycle_epoch ||
       !backing_read(handle,acl_backing_ids,7u,out) ||
       !c3_coex_probe_same_acl(&timing->identity,&out->before,handle) ||
       !c3_acl_epoch_current(&after) || before!=after)return false;
    return true;
}
#endif
#endif

#if C3_CIS_RE_ACL_BACKING_STAGE_PROBE || C3_CIS_RE_ACL_CONTROLLER_STAGE
#include "c3_rx_backing_plan.h"
#include "esp_log.h"
#include "c3_start_values.h"
static struct {
    c3_backing_observation_t binding;
    uint16_t saved[7][45], expected[7][45], source[45], source_expected[45];
    bool held;
} stage;
/* Free native activity records are halfword aligned. Save the complete record
 * so identity/opaque-field changes are detected, while writes remain confined
 * to the fourteen previously qualified offsets. No scheduler/MMIO stores. */
bool c3_coex_backing_stage(uint16_t handle,bool restore)
{
    if(!backing_scope_owned() || restore!=stage.held)return false;
    static c3_backing_observation_t fresh;
    if(!c3_coex_backing_observe(handle,acl_backing_ids,7u,&fresh) ||
       (restore && !c3_backing_observation_same(&stage.binding,&fresh,handle,acl_backing_ids,7u)))return false;
    /* Serialized owner-only staging scratch, never ISR/controller scratch. */
    static c3_rx_backing_source_t source;
    static c3_rx_backing_request_t requests[7];
    static c3_rx_backing_patch_t patches[7];
    if(!restore) {
        for(unsigned k=0;k<45u;++k)stage.source[k]=stage.source_expected[k]=((volatile const uint16_t *)fresh.source)[k];
        for(unsigned k=0;k<C3_RX_BACKING_WORDS;++k)source.words[k]=stage.source[c3_rx_backing_offsets[k]/2u];
        /* Source0 is freed advertising, NOT a constructed RX template.
         * Reconstruct only the existing constructor's qualified fourteen-word
         * projection in RAM (c3_rx_owner.c steps6/7 and start write-set audit).
         * raw28 is a synthetic planner precondition, never a native store:
         * no claim that this projection alone is ready for RF publication. */
        static c3_start_values_t values;
        if(!c3_start_values_query(&values))return false;
        static uint8_t projection[C3_RX_RECORD_BYTES];
        /* Reuse the already tested instruction-derived constructor builder;
         * raw channel0 is a scratch input only, never an RF submission. */
        if(!c3_rx_record_re_dtm_plan((const uint8_t *)stage.source,0u,
            values.antenna_bit7,values.antenna_bit6,projection))return false;
        for(unsigned k=0;k<C3_RX_BACKING_WORDS;++k) {
            unsigned offset=c3_rx_backing_offsets[k];
            source.words[k]=(uint16_t)(projection[offset]|((uint16_t)projection[offset+1u]<<8));
        }
        /* The separately audited start setter replaces indexed+24 low8. */
        source.words[7]=(uint16_t)((source.words[7]&0xff00u)|values.power_index);
        source.raw28=0u;
#if C3_CIS_RE_ACL_CONTROLLER_RX
        source.words[8]=(1000u+37u)/2u; /* Qualified native RX-window setter. */
#endif
        for(unsigned j=0;j<7u;++j)requests[j]=(c3_rx_backing_request_t){
            .access_address=0x61f370e9u+j*0x10000u,.crc_init=0x9d2301u+j,.channel=(uint8_t)(j+1u)};
        if(!c3_rx_backing_group_plan(&source,requests,7u,patches)) {
            ESP_LOGI("c3_backing_stage","template refusal format=%04x raw28=%04x",source.words[1],source.raw28);
            return false;
        }
    }
    bool valid=true;
    portENTER_CRITICAL(&s_snapshot_mux);
    uint8_t states[20];uint32_t manager;
    unsigned count=c3_sync_probe_manager_snapshot(states,&manager);
    valid=count==fresh.before.count && manager==fresh.before.manager;
#if C3_CIS_RE_ACL_TEMPLATE_STAGE_PROBE
    /* This variant writes template0, so retained scan state6 is insufficient:
     * require the observed FREE state0 plus the allocator exclusion. */
    if(valid)valid=states[0]==0u;
#endif
    /* Allocation exclusion does not prevent an ACL disconnect. Recheck the
     * entire manager shape and ACL pointer before touching free backing. */
    for(unsigned i=0;i<count && valid;++i)valid=states[i]==fresh.after.states[i];
    if(valid)valid=((volatile const uintptr_t *)lld_con_env)[handle]==fresh.after.link_env;
    for(unsigned j=0;j<7u && valid;++j) {
        volatile uint16_t *record=(volatile uint16_t *)fresh.targets[j].address;
        valid=states[acl_backing_ids[j]]==0u && record[1]==fresh.targets[j].native_identity;
        for(unsigned k=0;k<45u && valid;++k) {
            if(restore) {
#if C3_CIS_RE_ACL_CONTROLLER_RX
                if(j==0u && (k==37u || k==38u || k==39u))continue;
                if(j==0u && k==43u && (record[k]==0u || record[k]==0x0100u) &&
                   (stage.saved[j][k]==0u || stage.saved[j][k]==0x0100u)) {
                    stage.expected[j][k]=record[k];continue;
                }
#endif
                valid=record[k]==stage.expected[j][k];
            }
            else stage.saved[j][k]=stage.expected[j][k]=record[k];
        }
    }
    for(unsigned k=0;k<45u && valid;++k)
        valid=((volatile const uint16_t *)fresh.source)[k]==stage.source_expected[k];
    if(valid) {
        /* Mark ownership before the first write. Failure thereafter retains
         * both the receipt and the allocator guard; never blindly overwrite. */
        if(!restore){stage.binding=fresh;stage.held=true;}
#if C3_CIS_RE_ACL_TEMPLATE_STAGE_PROBE
        for(unsigned k=0;k<C3_RX_BACKING_WORDS;++k) {
            unsigned index=c3_rx_backing_offsets[k]/2u;
            uint16_t value=restore?stage.source[index]:source.words[k];
            ((volatile uint16_t *)fresh.source)[index]=value;
            stage.source_expected[index]=value;
        }
#endif
        for(unsigned j=0;j<7u;++j) {
            volatile uint16_t *record=(volatile uint16_t *)fresh.targets[j].address;
            for(unsigned k=0;k<C3_RX_BACKING_WORDS;++k) {
                unsigned index=c3_rx_backing_offsets[k]/2u;
                uint16_t value=restore?stage.saved[j][index]:patches[j].words[k];
                record[index]=value;stage.expected[j][index]=value;
            }
        }
        for(unsigned j=0;j<7u;++j)
            for(unsigned k=0;k<45u;++k)
                if(((volatile const uint16_t *)fresh.targets[j].address)[k]!=stage.expected[j][k])valid=false;
        for(unsigned k=0;k<45u;++k)
            if(((volatile const uint16_t *)fresh.source)[k]!=stage.source_expected[k])valid=false;
        if(valid && restore)stage.held=false;
    }
    portEXIT_CRITICAL(&s_snapshot_mux);
    return valid;
}
#if C3_CIS_RE_ACL_CONTROLLER_BIS
bool c3_coex_backing_select(uint16_t handle,uint32_t aa,uint32_t crc,uint8_t channel)
{
    if(!stage.held || channel>36u || crc>0xffffffu ||
       !c3_activity_guard_acl_constructor_authorized(handle))return false;
    volatile uint16_t *record=(volatile uint16_t *)stage.binding.targets[0].address;
    bool valid=true;
    portENTER_CRITICAL(&s_snapshot_mux);
    for(unsigned i=0;i<45u;++i)if(record[i]!=stage.expected[0][i])valid=false;
    if(valid) {
        uint16_t values[5]={(uint16_t)aa,(uint16_t)(aa>>16),(uint16_t)crc,
            (uint16_t)((record[9]&0xff00u)|(crc>>16)),(uint16_t)((record[11]&~63u)|channel)};
        const uint8_t indices[5]={6,7,8,9,11};
        for(unsigned i=0;i<5u;++i)record[indices[i]]=stage.expected[0][indices[i]]=values[i];
        for(unsigned i=0;i<45u;++i)if(record[i]!=stage.expected[0][i])valid=false;
    }
    portEXIT_CRITICAL(&s_snapshot_mux);return valid;
}
#if C3_CIS_RE_ACL_STREAM_PAIR_RX_FIRST
bool c3_coex_channel_switch_prepare(uint16_t handle,uint8_t channel,c3_coex_channel_switch_t *out)
{
    if(!out || channel>36u || !stage.held || !c3_activity_guard_acl_constructor_authorized(handle))return false;
    volatile uint16_t *record=(volatile uint16_t *)stage.binding.targets[0].address;
    for(unsigned i=0;i<45u;++i)if(record[i]!=stage.expected[0][i])return false;
    *out=(c3_coex_channel_switch_t){.address=(uintptr_t)&record[11],.before=record[11],
        .after=(uint16_t)((record[11]&~63u)|channel),.ready=true};return true;
}
bool IRAM_ATTR c3_coex_channel_switch_apply(c3_coex_channel_switch_t *value)
{
    if(!value || !value->ready || !stage.held ||
       value->address!=stage.binding.targets[0].address+22u ||
       stage.expected[0][11]!=value->before)return false;
    volatile uint16_t *word=(volatile uint16_t *)value->address;
    if(*word!=value->before)return false;
    *word=value->after;stage.expected[0][11]=value->after;
    value->ready=false;return *word==value->after;
}
#endif
#endif

#endif

#if C3_CIS_RE_ACL_CONSTRUCTOR_SCOPE_PROBE
#include "c3_rx_owner.h"
extern uint8_t rwip_priority[];
static uint8_t constructor_image[44],constructor_expected[44];
static bool constructor_prepared;
bool c3_coex_constructor_image(bool discard)
{
    if(!c3_activity_guard_acl_constructor_owned() ||
       !c3_activity_guard_acl_radio_ready() || discard!=constructor_prepared)return false;
    if(discard) {
        for(unsigned i=0;i<44u;++i)
            if(constructor_image[i]!=constructor_expected[i])return false;
        for(unsigned i=0;i<44u;++i)constructor_image[i]=constructor_expected[i]=0u;
        constructor_prepared=false;return true;
    }
    if(!c3_rx_owner_helpers_qualified())return false;
    uint32_t coarse,fine;
    c3_bt_probe_time_read(&coarse,&fine);
    if(!c3_rx_record_re_env_plan(coarse,rwip_priority[12],rwip_priority[13],
       r_ip_funcs_p[508u/4u],r_ip_funcs_p[504u/4u],constructor_image))return false;
    for(unsigned i=0;i<44u;++i)constructor_expected[i]=constructor_image[i];
    constructor_prepared=true;return true;
}
#endif
