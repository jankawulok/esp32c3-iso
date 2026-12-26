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
#include "esp_attr.h"
#include "c3_rx_backing_plan.h"
#include "esp_log.h"
#include "c3_start_values.h"
#if C3_CIS_RE_HW_DEBUG_GUARD
#include "c3_hw_debug.h"
#endif
static DRAM_ATTR struct {
    c3_backing_observation_t binding;
    uint16_t saved[7][45], expected[7][45], source[45], source_expected[45];
    uint16_t staged_rx_reset[3];
    bool held, standalone;
} stage;
static bool backing_authorized_for(uint16_t handle)
{
#if C3_CIS_RE_STANDALONE_STREAM
    if(handle==UINT16_MAX)return stage.standalone && c3_activity_guard_standalone_active();
#endif
    return c3_activity_guard_acl_constructor_authorized(handle);
}
/* Free native activity records are halfword aligned. Save the complete record
 * so identity/opaque-field changes are detected, while writes remain confined
 * to the fourteen previously qualified offsets. No scheduler/MMIO stores. */
bool c3_coex_backing_stage(uint16_t handle,bool restore)
{
    if(!backing_scope_owned() || restore!=stage.held)return false;
#if C3_CIS_RE_HW_DEBUG_GUARD
    if(restore) {
        for(unsigned a=0u;a<2u;++a) {
            c3_hw_debug_hit_t hit={0};
            if(c3_hw_debug_area_poll(a,&hit,true))
                ESP_LOGI("c3_hw_debug","area=%u fired=%u raw=%03" PRIx32 " pc=%08" PRIx32 " sp=%08" PRIx32,
                    a,hit.fired,hit.raw_status,hit.pc,hit.sp);
            (void)c3_hw_debug_area_disarm(a);
        }
    }
#endif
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
        if(!restore){
            stage.binding=fresh;stage.held=true;
            for(unsigned i=0;i<3u;++i)stage.staged_rx_reset[i]=patches[0].words[11u+i];
        }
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
#if C3_CIS_RE_HW_DEBUG_GUARD
    if(valid && !restore) {
        uintptr_t r43=stage.binding.targets[0].address+86u;
        uintptr_t r1=stage.binding.targets[1].address;
        bool a0=c3_hw_debug_area_arm(0u,r43,r43+1u,false,true,false);
        bool a1=c3_hw_debug_area_arm(1u,r1,r1+89u,false,true,false);
        ESP_LOGI("c3_hw_debug","armed area0=%08" PRIxPTR "..%08" PRIxPTR "(%u) area1=%08" PRIxPTR "..%08" PRIxPTR "(%u)",
            r43,r43+1u,a0,r1,r1+89u,a1);
    }
#endif
    return valid;
}
#if C3_CIS_RE_STANDALONE_STREAM
static const uint8_t standalone_backing_id = 8u;
bool c3_coex_backing_stage_standalone(bool restore)
{
    if(!c3_activity_guard_standalone_owned() || restore!=stage.held ||
       (restore && !stage.standalone))return false;
    c3_backing_observation_t init={0};
    static c3_rx_backing_source_t source;
    static c3_rx_backing_request_t requests[1];
    static c3_rx_backing_patch_t patches[1];
    uint8_t states[20];uint32_t manager=0u;
    unsigned count=c3_sync_probe_manager_snapshot(states,&manager);
    if(!restore) {
        if(count<9u || count>10u || states[standalone_backing_id]!=0u)return false;
        uintptr_t mapper=r_plf_funcs_p[188u/4u];
        if(!mapper)return false;
        uintptr_t src_addr=map_record(mapper,0x400u+(states[0]==0u?0u:90u*standalone_backing_id));
        if(!internal(src_addr,90u) || (src_addr&1u))return false;
        init.source=src_addr;init.before.count=(uint8_t)count;init.before.manager=manager;
        init.count=1u;
        uintptr_t addr=map_record(mapper,0x400u+90u*standalone_backing_id);
        if(!internal(addr,90u) || (addr&1u))return false;
        init.targets[0].activity=standalone_backing_id;init.targets[0].address=addr;
        for(unsigned k=0u;k<45u;++k)stage.source[k]=((volatile const uint16_t *)src_addr)[k];
        static c3_start_values_t values;
        if(!c3_start_values_query(&values))return false;
        static uint8_t projection[C3_RX_RECORD_BYTES];
        if(!c3_rx_record_re_dtm_plan((const uint8_t *)stage.source,0u,
            values.antenna_bit7,values.antenna_bit6,projection))return false;
        for(unsigned k=0u;k<C3_RX_BACKING_WORDS;++k) {
            unsigned offset=c3_rx_backing_offsets[k];
            source.words[k]=(uint16_t)(projection[offset]|((uint16_t)projection[offset+1u]<<8));
        }
        source.words[7]=(uint16_t)((source.words[7]&0xff00u)|values.power_index);
        source.raw28=0u;
#if C3_CIS_RE_ACL_CONTROLLER_RX
        source.words[8]=(1000u+37u)/2u;
#endif
        requests[0]=(c3_rx_backing_request_t){
            .access_address=0x61f370e9u,.crc_init=0x9d2301u,.channel=1u};
        if(!c3_rx_backing_group_plan(&source,requests,1u,patches))return false;
    }
    bool valid=true;
    portENTER_CRITICAL(&s_snapshot_mux);
    uint8_t cur_states[20];uint32_t cur_manager=0u;
    unsigned cur_count=c3_sync_probe_manager_snapshot(cur_states,&cur_manager);
    if(!restore) {
        valid=cur_count==count && cur_manager==manager && cur_states[standalone_backing_id]==0u;
        if(valid) {
            volatile uint16_t *record=(volatile uint16_t *)init.targets[0].address;
            init.targets[0].native_identity=record[1];
            for(unsigned k=0u;k<45u;++k)stage.saved[0][k]=stage.expected[0][k]=record[k];
            stage.binding=init;stage.held=true;stage.standalone=true;
            for(unsigned i=0u;i<3u;++i)stage.staged_rx_reset[i]=patches[0].words[11u+i];
            for(unsigned k=0u;k<C3_RX_BACKING_WORDS;++k) {
                unsigned index=c3_rx_backing_offsets[k]/2u;
                uint16_t value=patches[0].words[k];
                record[index]=value;stage.expected[0][index]=value;
            }
            for(unsigned k=0u;k<45u && valid;++k)
                if(((volatile const uint16_t *)stage.binding.targets[0].address)[k]!=stage.expected[0][k])valid=false;
        }
    } else {
        valid=cur_count==stage.binding.before.count && cur_manager==stage.binding.before.manager;
        if(valid) {
            volatile uint16_t *record=(volatile uint16_t *)stage.binding.targets[0].address;
            if(cur_states[standalone_backing_id]!=0u || record[1]!=stage.binding.targets[0].native_identity) {
                valid=false;
            } else {
                for(unsigned k=0u;k<45u && valid;++k) {
#if C3_CIS_RE_ACL_CONTROLLER_RX
                    if(k==37u || k==38u || k==39u)continue;
                    if(k==43u && (record[k]==0u || record[k]==0x0100u) &&
                       (stage.saved[0][k]==0u || stage.saved[0][k]==0x0100u)) {
                        stage.expected[0][k]=record[k];continue;
                    }
#endif
                    valid=record[k]==stage.expected[0][k];
                }
            }
        }
        if(valid) {
            volatile uint16_t *record=(volatile uint16_t *)stage.binding.targets[0].address;
            for(unsigned k=0u;k<C3_RX_BACKING_WORDS;++k) {
                unsigned index=c3_rx_backing_offsets[k]/2u;
                uint16_t value=stage.saved[0][index];
                record[index]=value;stage.expected[0][index]=value;
            }
            for(unsigned k=0u;k<45u && valid;++k)
                if(((volatile const uint16_t *)stage.binding.targets[0].address)[k]!=stage.expected[0][k])valid=false;
            if(valid){stage.held=false;stage.standalone=false;}
        }
    }
    portEXIT_CRITICAL(&s_snapshot_mux);
    return valid;
}
bool c3_coex_backing_rearm_standalone(void)
{
    if(!c3_activity_guard_standalone_owned() || !stage.held || !stage.standalone)return false;
    bool valid=true;
    portENTER_CRITICAL(&s_snapshot_mux);
    uint8_t states[20];uint32_t manager=0u;
    unsigned count=c3_sync_probe_manager_snapshot(states,&manager);
    valid=count==stage.binding.before.count && manager==stage.binding.before.manager &&
        states[standalone_backing_id]==0u;
    volatile uint16_t *record=(volatile uint16_t *)stage.binding.targets[0].address;
    if(valid)valid=record[1]==stage.binding.targets[0].native_identity;
    for(unsigned k=0u;k<45u && valid;++k) {
        if(k==37u || k==38u || k==39u)continue;
        if(k==43u && (record[k]==0u || record[k]==0x0100u) &&
           (stage.saved[0][k]==0u || stage.saved[0][k]==0x0100u)) {
            stage.expected[0][k]=record[k];continue;
        }
        valid=record[k]==stage.expected[0][k];
    }
    if(valid) {
        for(unsigned i=0u;i<3u;++i)
            record[37u+i]=stage.expected[0][37u+i]=stage.staged_rx_reset[i];
        for(unsigned k=0u;k<45u;++k)
            if(record[k]!=stage.expected[0][k])valid=false;
    }
    portEXIT_CRITICAL(&s_snapshot_mux);
    return valid;
}
#endif
#if C3_CIS_RE_ACL_CONTROLLER_STREAM
bool c3_coex_backing_rearm(uint16_t handle)
{
    if(!backing_scope_owned() || !stage.held ||
       !c3_activity_guard_acl_constructor_authorized(handle))return false;
    bool valid=true;
    portENTER_CRITICAL(&s_snapshot_mux);
    uint8_t states[20];uint32_t manager;
    unsigned count=c3_sync_probe_manager_snapshot(states,&manager);
    valid=count==stage.binding.before.count && manager==stage.binding.before.manager;
    for(unsigned i=0;i<count && valid;++i)valid=states[i]==stage.binding.after.states[i];
    if(valid)valid=((volatile const uintptr_t *)lld_con_env)[handle]==stage.binding.after.link_env;
    for(unsigned j=0;j<7u && valid;++j)valid=states[acl_backing_ids[j]]==0u;
    volatile uint16_t *record=(volatile uint16_t *)stage.binding.targets[0].address;
    if(valid)valid=record[1]==stage.binding.targets[0].native_identity;
    for(unsigned k=0;k<45u && valid;++k) {
        if(k==37u || k==38u || k==39u)continue;
        if(k==43u && (record[k]==0u || record[k]==0x0100u) &&
           (stage.saved[0][k]==0u || stage.saved[0][k]==0x0100u)) {
            stage.expected[0][k]=record[k];continue;
        }
        valid=record[k]==stage.expected[0][k];
    }
    if(valid) {
        for(unsigned i=0;i<3u;++i)
            record[37u+i]=stage.expected[0][37u+i]=stage.staged_rx_reset[i];
        for(unsigned k=0;k<45u;++k)
            if(record[k]!=stage.expected[0][k])valid=false;
    }
    portEXIT_CRITICAL(&s_snapshot_mux);
    return valid;
}
#endif
#if C3_CIS_RE_ACL_CONTROLLER_BIS
bool c3_coex_backing_select(uint16_t handle,uint32_t aa,uint32_t crc,uint8_t channel)
{
    if(!stage.held || channel>36u || crc>0xffffffu ||
       !backing_authorized_for(handle))return false;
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
    if(!out || channel>36u || !stage.held || !backing_authorized_for(handle))return false;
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
#if C3_CIS_RE_ACL_STREAM_ISR_CHAIN || C3_CIS_RE_RMT_COPY_RECOVERY
bool c3_coex_bis_rearm_prepare(uint16_t handle,uint32_t next_aa,uint32_t next_crc,
    uint8_t next_channel,c3_bis_isr_rearm_t *out)
{
    if(!stage.held || !out || next_channel>36u || next_crc>0xffffffu ||
       !backing_authorized_for(handle))return false;
    volatile uint16_t *record=(volatile uint16_t *)stage.binding.targets[0].address;
    bool valid=true;
    portENTER_CRITICAL(&s_snapshot_mux);
    for(unsigned i=0;i<45u;++i)if(record[i]!=stage.expected[0][i])valid=false;
    if(valid)valid=c3_bis_isr_rearm_prepare(stage.binding.targets[0].address,
        stage.expected[0],stage.saved[0],stage.staged_rx_reset,
        next_aa,next_crc,next_channel,out);
    portEXIT_CRITICAL(&s_snapshot_mux);
    return valid;
}
bool IRAM_ATTR c3_coex_bis_rearm_apply(c3_bis_isr_rearm_t *plan)
{
    if(!plan || !stage.held)return false;
    return c3_bis_isr_rearm_apply(plan,
        (volatile uint16_t *)stage.binding.targets[0].address,stage.expected[0]);
}
#endif
#if C3_CIS_RE_RMT_COPY_RECOVERY
static void seed_virtual_bis_words(uint16_t virt[45],uint32_t aa,uint32_t crc,uint8_t ch)
{
    virt[6]=(uint16_t)aa;
    virt[7]=(uint16_t)(aa>>16);
    virt[8]=(uint16_t)crc;
    virt[9]=(uint16_t)((virt[9]&0xff00u)|(crc>>16));
    virt[11]=(uint16_t)((virt[11]&~63u)|ch);
}
bool c3_coex_bis_recovery_prepare(uint16_t handle,uint32_t aa,uint32_t crc,
    const uint8_t channels[3],unsigned count,c3_coex_bis_recovery_rearm_t *out)
{
    if(!stage.held || !channels || !out || count<1u || count>3u || crc>0xffffffu ||
       !backing_authorized_for(handle))return false;
    for(unsigned i=0;i<count;++i)if(channels[i]>36u)return false;
    volatile uint16_t *record=(volatile uint16_t *)stage.binding.targets[0].address;
    bool valid=true;
    uint16_t virt0[45], virt1[45];
    portENTER_CRITICAL(&s_snapshot_mux);
    for(unsigned i=0;i<45u;++i) {
        if(record[i]!=stage.expected[0][i])valid=false;
        virt0[i]=virt1[i]=stage.expected[0][i];
    }
    *out=(c3_coex_bis_recovery_rearm_t){0};
    if(valid && count>=2u) {
        seed_virtual_bis_words(virt0,aa,crc,channels[0]);
        valid=c3_bis_isr_rearm_prepare(stage.binding.targets[0].address,
            virt0,stage.saved[0],stage.staged_rx_reset,aa,crc,channels[1],&out->step_0_1);
    }
    if(valid && count>=3u) {
        seed_virtual_bis_words(virt1,aa,crc,channels[1]);
        valid=c3_bis_isr_rearm_prepare(stage.binding.targets[0].address,
            virt1,stage.saved[0],stage.staged_rx_reset,aa,crc,channels[2],&out->step_1_2) &&
            c3_bis_isr_rearm_prepare(stage.binding.targets[0].address,
            virt0,stage.saved[0],stage.staged_rx_reset,aa,crc,channels[2],&out->step_0_2);
    }
    portEXIT_CRITICAL(&s_snapshot_mux);
    return valid;
}
bool c3_coex_bis_chain_from_recovery_prepare(uint16_t handle,
    uint32_t bis1_aa,uint32_t bis1_crc,const uint8_t bis1_channels[3],unsigned bis1_count,
    uint32_t bis2_aa,uint32_t bis2_crc,uint8_t bis2_ch0,
    c3_bis_isr_rearm_t out_chain[3])
{
    if(!stage.held || !bis1_channels || !out_chain || bis1_count<1u || bis1_count>3u ||
       bis1_crc>0xffffffu || bis2_crc>0xffffffu || bis2_ch0>36u ||
       !backing_authorized_for(handle))return false;
    for(unsigned i=0;i<bis1_count;++i)if(bis1_channels[i]>36u)return false;
    volatile uint16_t *record=(volatile uint16_t *)stage.binding.targets[0].address;
    bool valid=true;
    uint16_t virt[45];
    portENTER_CRITICAL(&s_snapshot_mux);
    for(unsigned i=0;i<45u;++i) {
        if(record[i]!=stage.expected[0][i])valid=false;
        virt[i]=stage.expected[0][i];
    }
    for(unsigned i=0;i<3u;++i)out_chain[i]=(c3_bis_isr_rearm_t){0};
    for(unsigned i=0;i<bis1_count && valid;++i) {
        seed_virtual_bis_words(virt,bis1_aa,bis1_crc,bis1_channels[i]);
        valid=c3_bis_isr_rearm_prepare(stage.binding.targets[0].address,
            virt,stage.saved[0],stage.staged_rx_reset,
            bis2_aa,bis2_crc,bis2_ch0,&out_chain[i]);
    }
    portEXIT_CRITICAL(&s_snapshot_mux);
    return valid;
}
bool c3_coex_bis_seq_rearm_prepare(uint16_t handle,
    const uint32_t aa[6],const uint32_t crc[6],const uint8_t ch[6],
    unsigned count,c3_bis_isr_rearm_t out_steps[15])
{
    if(!stage.held || !aa || !crc || !ch || !out_steps || count<2u || count>6u ||
       !backing_authorized_for(handle))return false;
    for(unsigned i=0u;i<count;++i) {
        if(crc[i]>0xffffffu || ch[i]>36u)return false;
    }
    volatile uint16_t *record=(volatile uint16_t *)stage.binding.targets[0].address;
    bool valid=true;
    uint16_t virt[45];
    portENTER_CRITICAL(&s_snapshot_mux);
    for(unsigned i=0u;i<45u;++i) {
        if(record[i]!=stage.expected[0][i])valid=false;
        virt[i]=stage.expected[0][i];
    }
    for(unsigned i=0u;i<15u;++i)out_steps[i]=(c3_bis_isr_rearm_t){0};
    for(unsigned to=1u;to<count && valid;++to) {
        for(unsigned from=0u;from<to && valid;++from) {
            unsigned idx=to*(to-1u)/2u+from;
            seed_virtual_bis_words(virt,aa[from],crc[from],ch[from]);
            valid=c3_bis_isr_rearm_prepare(stage.binding.targets[0].address,
                virt,stage.saved[0],stage.staged_rx_reset,
                aa[to],crc[to],ch[to],&out_steps[idx]);
        }
    }
    portEXIT_CRITICAL(&s_snapshot_mux);
    return valid;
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
