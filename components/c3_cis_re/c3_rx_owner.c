#include "c3_rx_owner.h"
#include "c3_radio_callback_probe.h"
#include "c3_activity_guard.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include <stdint.h>
#include <inttypes.h>
#include <stdatomic.h>

/* Recovered module table offsets and call sites; see static_receive_owner.md.
 * Symbol addresses validate table identity, never infer a C allocator ABI. */
extern uintptr_t *r_modules_funcs_p;
extern uintptr_t *r_ip_funcs_p, *r_plf_funcs_p;
extern uint8_t r_ke_malloc[], r_ke_free[];
extern uint8_t r_lld_test_start[], rwip_priority[], rwip_rf[];
extern uint8_t r_lld_test_cleanup[];
extern uint8_t *lld_test_env;
static DRAM_ATTR uint32_t s_storage[11];
static DRAM_ATTR uintptr_t s_alloc, s_free;
#if C3_CIS_RE_RX_REPLACE_CONSTRUCTOR
static DRAM_ATTR uintptr_t s_constructor;
#endif
#if C3_CIS_RE_RX_REPLACE_CLEANUP
static DRAM_ATTR uintptr_t s_cleanup;
#endif
#if C3_CIS_RE_RX_REPLACE_RETIRED_STOP
extern uintptr_t *r_osi_funcs_p;
extern uint8_t r_lld_test_stop[], r_lld_test_stop_hack[];
extern uint8_t r_ke_msg_alloc[], r_ke_msg_send[], r_rf_force_agc_enable[];
static DRAM_ATTR uintptr_t s_stop;
static DRAM_ATTR uint32_t s_stopped, s_stop_bad;
static DRAM_ATTR uint32_t s_stop_mode_before, s_stop_mode_after;
static DRAM_ATTR uint32_t s_stop_control_before, s_stop_control_after;
#endif
static DRAM_ATTR bool s_in_use;
static DRAM_ATTR uint32_t s_acquired, s_released, s_rejected;
static DRAM_ATTR atomic_uint s_generation;
uint32_t c3_rx_owner_generation(void)
{ return atomic_load_explicit(&s_generation,memory_order_acquire); }
static DRAM_ATTR uint32_t s_constructed, s_constructor_bad, s_constructor_step;
static DRAM_ATTR uint32_t s_cleaned, s_cleanup_bad;
static DRAM_ATTR portMUX_TYPE s_install_mux = portMUX_INITIALIZER_UNLOCKED;
#if C3_CIS_RE_RX_PINNED_HELPERS
extern uint8_t r_rf_force_agc_enable[],r_bt_rma_get_ant_by_act[];
extern uint8_t r_bt_rma_apply_rule_cs_idx[],r_bt_rma_apply_rule_cs_fmt[];
extern uint8_t r_bt_rtp_get_txpwr_idx_by_act_hack[],r_bt_rtp_apply_rule_cs_idx[],r_bt_rtp_apply_rule_cs_fmt[];
extern uint8_t r_rf_util_cs_fmt_convert[],r_sdk_config_get_opts[],r_sdk_cfg_priv_opts_ext_get[];
extern uint8_t r_lld_test_set_tx_power[];
extern uint8_t r_emi_get_mem_addr_by_offset[];
static DRAM_ATTR uint32_t s_helpers_checked,s_helpers_rejected;
bool IRAM_ATTR c3_rx_owner_helpers_qualified(void)
{
    ++s_helpers_checked;
    uintptr_t m=(uintptr_t)r_modules_funcs_p,p=(uintptr_t)r_plf_funcs_p,i=(uintptr_t)r_ip_funcs_p;
    if(m<0x3fc80000u || m>0x3fce0000u-528u || (m&3u) ||
       p<0x3fc80000u || p>0x3fce0000u-248u || (p&3u) ||
       i<0x3fc80000u || i>0x3fce0000u-536u || (i&3u))goto bad;
    const volatile uintptr_t *modules=(const volatile uintptr_t *)m;
    const volatile uintptr_t *platform=(const volatile uintptr_t *)p;
    if(*(volatile uintptr_t *)(rwip_rf+4u)!=(uintptr_t)r_rf_force_agc_enable ||
       *(volatile uintptr_t *)(rwip_rf+28u)!=(uintptr_t)r_bt_rtp_get_txpwr_idx_by_act_hack ||
       modules[480u/4u]!=(uintptr_t)r_bt_rma_get_ant_by_act ||
       modules[476u/4u]!=(uintptr_t)r_bt_rma_apply_rule_cs_idx ||
       modules[464u/4u]!=(uintptr_t)r_bt_rma_apply_rule_cs_fmt ||
       modules[520u/4u]!=(uintptr_t)r_bt_rtp_get_txpwr_idx_by_act_hack ||
       modules[516u/4u]!=(uintptr_t)r_bt_rtp_apply_rule_cs_idx ||
       modules[504u/4u]!=(uintptr_t)r_bt_rtp_apply_rule_cs_fmt ||
       modules[524u/4u]!=(uintptr_t)r_rf_util_cs_fmt_convert ||
       platform[56u/4u]!=(uintptr_t)r_sdk_config_get_opts ||
       platform[244u/4u]!=(uintptr_t)r_sdk_cfg_priv_opts_ext_get ||
       platform[188u/4u]!=(uintptr_t)r_emi_get_mem_addr_by_offset ||
       ((volatile uintptr_t *)i)[532u/4u]!=(uintptr_t)r_lld_test_set_tx_power)goto bad;
    return true;
bad:
    ++s_helpers_rejected;return false;
}
#endif

#if C3_CIS_RE_RX_REPLACE_CONSTRUCTOR
/* Raw table calls retain only the arguments evidenced at each call site. */
static uintptr_t IRAM_ATTR raw_call1(uintptr_t fn, uintptr_t arg)
{
    register uintptr_t av0 __asm__("a0") = arg;
    __asm__ volatile("jalr ra, %1, 0" : "+r"(av0) : "r"(fn)
        : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return av0;
}

#if C3_CIS_RE_RX_REPLACE_CLEANUP
static uintptr_t IRAM_ATTR replacement_cleanup(uintptr_t reset)
{
    if (lld_test_env != (uint8_t *)s_storage)
        return raw_call1(s_cleanup, reset);
    if (!s_in_use || *((volatile uint8_t *)s_storage + 38u) != 0u ||
        *((volatile uint8_t *)s_storage + 42u) != 0u ||
        !c3_radio_callback_probe_stop_retired()) {
        ++s_cleanup_bad;
        return 0u; /* Retain global and static ownership; never fake a release. */
    }
    s_in_use = false;
    ++s_released;
    lld_test_env = NULL;
    ++s_cleaned;
    return 0u;
}
#endif

#if C3_CIS_RE_RX_REPLACE_RETIRED_STOP
static uintptr_t IRAM_ATTR raw_call0(uintptr_t fn)
{
    register uintptr_t av0 __asm__("a0");
    __asm__ volatile("jalr ra, %1, 0" : "=r"(av0) : "r"(fn)
        : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return av0;
}

static uintptr_t IRAM_ATTR raw_call2(uintptr_t fn, uintptr_t a, uintptr_t b)
{
    register uintptr_t av0 __asm__("a0") = a;
    register uintptr_t av1 __asm__("a1") = b;
    __asm__ volatile("jalr ra, %2, 0" : "+r"(av0), "+r"(av1) : "r"(fn)
        : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return av0;
}

static uintptr_t IRAM_ATTR raw_call4(uintptr_t fn, uintptr_t a, uintptr_t b,
                                    uintptr_t c, uintptr_t d)
{
    register uintptr_t av0 __asm__("a0") = a;
    register uintptr_t av1 __asm__("a1") = b;
    register uintptr_t av2 __asm__("a2") = c;
    register uintptr_t av3 __asm__("a3") = d;
    __asm__ volatile("jalr ra, %4, 0" : "+r"(av0), "+r"(av1), "+r"(av2), "+r"(av3)
        : "r"(fn) : "ra", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return av0;
}

/* Control-command task only. Reconstruct the inactive RX branch of the pinned
 * archive stop_hack +0x56..0xcc, never the active stop/state2 branch.
 * See receive_constructor_reconstruction.md for each raw argument/store. */
static uintptr_t replacement_retired_stop(void)
{
    if (lld_test_env != (uint8_t *)s_storage) return raw_call0(s_stop);
    if (xPortInIsrContext() || !r_osi_funcs_p || !r_ip_funcs_p ||
        !r_modules_funcs_p || !r_plf_funcs_p) { ++s_stop_bad; return 12u; }
    uintptr_t enter = r_osi_funcs_p[20u / 4u];
    uintptr_t leave = r_osi_funcs_p[24u / 4u];
    uintptr_t remove = r_ip_funcs_p[1720u / 4u];
    uintptr_t cleanup = r_ip_funcs_p[500u / 4u];
    uintptr_t mapper = r_plf_funcs_p[188u / 4u];
    uintptr_t alloc = r_modules_funcs_p[200u / 4u];
    uintptr_t send = r_modules_funcs_p[224u / 4u];
    uintptr_t rf = *(const uintptr_t *)(rwip_rf + 4u);
    if (!enter || !leave || !remove || !mapper ||
        cleanup != (uintptr_t)replacement_cleanup ||
        alloc != (uintptr_t)r_ke_msg_alloc || send != (uintptr_t)r_ke_msg_send ||
        rf != (uintptr_t)r_rf_force_agc_enable) { ++s_stop_bad; return 12u; }
    (void)raw_call0(enter);
    uintptr_t result = 12u;
    if (!s_in_use || lld_test_env != (uint8_t *)s_storage ||
        *((volatile uint8_t *)s_storage + 38u) != 0u ||
        *((volatile uint8_t *)s_storage + 42u) != 0u ||
        !c3_radio_callback_probe_stop_retired()) goto out;
    uintptr_t record = raw_call1(mapper, 0x400u);
    if (record < 0x3fc80000u || record > 0x3fce0000u - 90u || (record & 1u)) goto out;
    s_stop_mode_before = *(volatile uint32_t *)0x60031000u;
    s_stop_control_before = *(volatile uint32_t *)0x600310d0u;
    (void)raw_call1(rf, 1u); /* Pinned ROM target is ret; preserve native call. */
    (void)raw_call2(remove, (uintptr_t)s_storage, 0u);
    /* Native control-message allocation, outside ISR/RX callbacks. Keep native
     * transport ownership; no packet-path or per-SDU allocation is introduced. */
    uintptr_t message = raw_call4(alloc, 522u, 0u, 255u, 4u);
    if (message < 0x3fc80000u || message > 0x3fce0000u - 4u || (message & 1u)) goto out;
    *(volatile uint8_t *)message = 0u;
    *(volatile uint16_t *)(message + 2u) = *(volatile uint16_t *)(record + 74u);
    (void)raw_call1(send, message);
    (void)raw_call1(cleanup, 0u);
    if (s_in_use || lld_test_env != NULL) goto out;
    s_stop_mode_after = *(volatile uint32_t *)0x60031000u;
    s_stop_control_after = *(volatile uint32_t *)0x600310d0u;
    ++s_stopped;
    result = 0u;
out:
    if (result) ++s_stop_bad;
    (void)raw_call0(leave);
    return result;
}
#endif

static uintptr_t IRAM_ATTR replacement_constructor(uintptr_t request)
{
    s_constructor_step=1u;
    if (request < 0x3fc80000u || request > 0x3fce0000u - 5u) {
        ++s_constructor_bad;
        return 18u; /* Invalid parameters: evidenced HCI RX caller status. */
    }
    s_constructor_step=2u;
    const volatile uint8_t *input = (const volatile uint8_t *)request;
    if (input[0] != 0u || input[1] != 19u || input[4] != 2u) {
#if C3_CIS_RE_ACL_RADIO_SCOPE
        /* Do not delegate an unexpected test profile to native global DTM
         * setup while an identity-bound ACL lease exists. */
        if(c3_activity_guard_acl_radio_active())return 18u;
#endif
        return raw_call1(s_constructor, request);
    }
    if (s_in_use || lld_test_env != NULL) return 12u;
    if(!c3_rx_owner_helpers_qualified()) { ++s_constructor_bad;return 12u; }
    if (!r_plf_funcs_p || !r_ip_funcs_p || !r_modules_funcs_p) {
        ++s_constructor_bad;
        return 12u;
    }
    uintptr_t mapper = r_plf_funcs_p[188u / 4u];
    uintptr_t clock = r_ip_funcs_p[612u / 4u];
    uintptr_t channel = r_ip_funcs_p[512u / 4u];
    uintptr_t insert = r_ip_funcs_p[1712u / 4u];
    uintptr_t coex = r_modules_funcs_p[480u / 4u];
    uintptr_t rf = *(const uintptr_t *)(rwip_rf + 4u);
    if (!mapper || !clock || !channel || !insert || !coex || !rf ||
        !r_ip_funcs_p[504u / 4u] || !r_ip_funcs_p[508u / 4u]) {
        ++s_constructor_bad;
        return 12u;
    }
#if C3_CIS_RE_RX_CONSTRUCTOR_NORMAL_MODE
    /* Exclusive idle experiment: refuse inherited test/stop mode. */
    if ((*(volatile uint32_t *)0x60031000u & 0x04004000u) ||
        (*(volatile uint32_t *)0x600310d0u & 0x08000000u)) {
        ++s_constructor_bad;
        return 12u;
    }
#endif
    s_constructor_step=3u;
    uintptr_t base = raw_call1(mapper, 0x400u);
    uintptr_t raw_channel = raw_call1(channel, input[1]);
    if (base < 0x3fc80000u || base > 0x3fce0000u - 90u ||
        (base & 1u) || raw_channel > 63u) {
        ++s_constructor_bad;
        return 18u;
    }
    s_constructor_step=4u;
    uintptr_t coarse = raw_call1(clock, 0u);
    if (coarse > 0x0fffffffu) { ++s_constructor_bad; return 12u; }
    s_constructor_step=5u;
    if (!c3_radio_callback_probe_owner_begin()) {
        ++s_constructor_bad;
        return 12u;
    }
    s_constructor_step=6u;
    /* ROM4002a15c..1b0: clear44 bytes and install scheduler fields. */
    volatile uint32_t *words = s_storage;
    for (unsigned i = 0; i < 11u; ++i) words[i] = 0u;
    volatile uint8_t *object = (volatile uint8_t *)s_storage;
    words[6] = r_ip_funcs_p[508u / 4u];
    words[8] = r_ip_funcs_p[504u / 4u];
    words[4] = 2500u;
    object[22] = rwip_priority[12];
    *(volatile uint16_t *)(object + 20u) = 0x6000u | (rwip_priority[13] & 15u);
    object[38] = 0u;
    object[39] = input[1];
    s_in_use = true;
    ++s_acquired;
    atomic_fetch_add_explicit(&s_generation,1u,memory_order_release);
    lld_test_env = (uint8_t *)s_storage;
    /* Default retains native test setup; opt-in normal mode omits it. */
#if !C3_CIS_RE_RX_CONSTRUCTOR_NORMAL_MODE
    volatile uint32_t *mode = (volatile uint32_t *)0x60031000u;
    volatile uint32_t *control = (volatile uint32_t *)0x600310d0u;
    *mode = (*mode & ~0x4000u) | 0x4000u;
    *control = (*control & ~0x08000000u) | 0x08000000u;
#endif
    volatile uint16_t *record = (volatile uint16_t *)base;
    record[37] = 0u; record[38] = 0u; record[39] = 0u;
    uint8_t bit7 = 0u, bit6 = 0u;
    register uintptr_t av0 __asm__("a0") = 29u;
    register uintptr_t av1 __asm__("a1") = 0u;
    register uintptr_t av2 __asm__("a2") = (uintptr_t)&bit7;
    register uintptr_t av3 __asm__("a3") = (uintptr_t)&bit6;
    __asm__ volatile("jalr ra, %4, 0" : "+r"(av0), "+r"(av1), "+r"(av2), "+r"(av3)
        : "r"(coex) : "ra", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    s_constructor_step=7u;
    if (bit7 > 1u || bit6 > 1u) {
        ++s_constructor_bad; /* Ambiguous helper side effects: retain owner. */
        return 12u;
    }
    record[0] = 29u;
    record[0] = (record[0] & ~0x80u) | ((uint16_t)bit7 << 7);
    record[0] = (record[0] & ~0x40u) | ((uint16_t)bit6 << 6);
    record[13] = 0x8026u;
    record[20] = 255u; record[21] = 0u;
    (void)raw_call1(rf, 0u);
    record[6] = 0x4129u; record[7] = 0x7176u;
    record[8] = 0x5555u; record[9] = 0x0055u;
    record[11] = (record[11] & ~63u) | raw_channel;
    record[2] = 0x1004u;
    record[37] = 0u; record[38] = 0u; record[39] = 0u;
    words[1] = coarse;
    s_constructor_step=8u;
    uintptr_t rc = raw_call1(insert, (uintptr_t)s_storage);
    if (rc != 0u) {
        ++s_constructor_bad; /* Never free on an ambiguous scheduler receipt. */
        return 12u;
    }
    object[42] = 0u;
    ++s_constructed;s_constructor_step=9u;
    return 0u;
}
#endif

static uintptr_t IRAM_ATTR owner_alloc(uintptr_t size, uintptr_t type)
{
    uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    /* ROM4002a138..140 passes44,0 then publishes a0 in lld_test_env. */
    if (caller == 0x4002a140u && size == 44u && type == 0u) {
        if (s_in_use || lld_test_env != NULL ||
            !c3_radio_callback_probe_owner_begin()) {
            ++s_rejected;
            return 0u;
        }
        s_in_use = true;
        ++s_acquired;
        atomic_fetch_add_explicit(&s_generation,1u,memory_order_release);
        /* Native constructor immediately clears all44 bytes. */
        return (uintptr_t)s_storage;
    }
    register uintptr_t av0 __asm__("a0") = size;
    register uintptr_t av1 __asm__("a1") = type;
    __asm__ volatile("jalr ra, %2, 0" : "+r"(av0), "+r"(av1)
        : "r"(s_alloc) : "ra", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return av0;
}

static uintptr_t IRAM_ATTR owner_free(uintptr_t object)
{
    if (object == (uintptr_t)s_storage) {
        /* Cleanup40029c86..8c calls module+272 then clears the global.
         * No static pointer may ever reach the native heap free routine. */
        if ((uintptr_t)__builtin_return_address(0) == 0x40029c8cu &&
            s_in_use && lld_test_env == (uint8_t *)s_storage &&
            *((volatile uint8_t *)s_storage + 42u) == 0u &&
            c3_radio_callback_probe_stop_retired()) {
            s_in_use = false;
            ++s_released;
        } else {
            ++s_rejected;
            /* Retain ownership on an unqualified cleanup path. */
        }
        return 0u;
    }
    register uintptr_t av0 __asm__("a0") = object;
    __asm__ volatile("jalr ra, %1, 0" : "+r"(av0) : "r"(s_free)
        : "ra", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
          "t0", "t1", "t2", "t3", "t4", "t5", "t6", "memory");
    return av0;
}

bool c3_rx_owner_install(void)
{
    bool installed = false;
    portENTER_CRITICAL(&s_install_mux);
    uintptr_t table = (uintptr_t)r_modules_funcs_p;
    if (table >= 0x3fc80000u && table <= 0x3fce0000u - 976u &&
        !(table & 3u) && lld_test_env == NULL && !s_in_use) {
#if C3_CIS_RE_RX_REPLACE_CONSTRUCTOR
        uintptr_t ip = (uintptr_t)r_ip_funcs_p;
        if (ip < 0x3fc80000u || ip > 0x3fce0000u - 1740u || (ip & 3u) ||
            (r_ip_funcs_p[536u / 4u] != (uintptr_t)r_lld_test_start &&
             r_ip_funcs_p[536u / 4u] != (uintptr_t)replacement_constructor)) {
            portEXIT_CRITICAL(&s_install_mux);
            return false;
        }
#if C3_CIS_RE_RX_REPLACE_RETIRED_STOP
        uintptr_t stop = r_ip_funcs_p[540u / 4u];
        if (stop != (uintptr_t)r_lld_test_stop && stop != (uintptr_t)r_lld_test_stop_hack &&
            stop != (uintptr_t)replacement_retired_stop) {
            portEXIT_CRITICAL(&s_install_mux);
            return false;
        }
#endif
#if C3_CIS_RE_RX_REPLACE_CLEANUP
        if (r_ip_funcs_p[500u / 4u] != (uintptr_t)r_lld_test_cleanup &&
            r_ip_funcs_p[500u / 4u] != (uintptr_t)replacement_cleanup) {
            portEXIT_CRITICAL(&s_install_mux);
            return false;
        }
#endif
#endif
        uintptr_t alloc = r_modules_funcs_p[288u / 4u];
        uintptr_t free = r_modules_funcs_p[272u / 4u];
        if (alloc == (uintptr_t)owner_alloc && free == (uintptr_t)owner_free) {
            installed = true;
        } else if (alloc == (uintptr_t)r_ke_malloc && free == (uintptr_t)r_ke_free) {
            s_alloc = alloc;
            s_free = free;
            r_modules_funcs_p[272u / 4u] = (uintptr_t)owner_free;
            r_modules_funcs_p[288u / 4u] = (uintptr_t)owner_alloc;
            installed = true;
        }
#if C3_CIS_RE_RX_REPLACE_CONSTRUCTOR
        if (installed && r_ip_funcs_p[536u / 4u] != (uintptr_t)replacement_constructor) {
            s_constructor = r_ip_funcs_p[536u / 4u];
            r_ip_funcs_p[536u / 4u] = (uintptr_t)replacement_constructor;
        }
#if C3_CIS_RE_RX_REPLACE_CLEANUP
        if (installed && r_ip_funcs_p[500u / 4u] != (uintptr_t)replacement_cleanup) {
            s_cleanup = r_ip_funcs_p[500u / 4u];
            r_ip_funcs_p[500u / 4u] = (uintptr_t)replacement_cleanup;
        }
#if C3_CIS_RE_RX_REPLACE_RETIRED_STOP
        if (installed && r_ip_funcs_p[540u / 4u] != (uintptr_t)replacement_retired_stop) {
            s_stop = r_ip_funcs_p[540u / 4u];
            r_ip_funcs_p[540u / 4u] = (uintptr_t)replacement_retired_stop;
        }
#endif
#endif
#endif
    }
    portEXIT_CRITICAL(&s_install_mux);
    return installed;
}

/* Task-only read-only inventory. Initial ROM table entries are not proof of
 * runtime dispatch: ble_base_funcs_reset patches the RTP/tx-power helpers. */
static bool helper_snapshot(uintptr_t out[13])
{
    if(xPortInIsrContext())return false;
    portENTER_CRITICAL(&s_install_mux);
    uintptr_t modules=(uintptr_t)r_modules_funcs_p;
    uintptr_t platform=(uintptr_t)r_plf_funcs_p,ip=(uintptr_t)r_ip_funcs_p;
    if(modules<0x3fc80000u || modules>0x3fce0000u-528u || (modules&3u) ||
       platform<0x3fc80000u || platform>0x3fce0000u-248u || (platform&3u) ||
       ip<0x3fc80000u || ip>0x3fce0000u-536u || (ip&3u)) {
        portEXIT_CRITICAL(&s_install_mux);return false;
    }
    out[0]=*(volatile uintptr_t *)(rwip_rf+4u);
    out[1]=*(volatile uintptr_t *)(rwip_rf+28u);
    const unsigned offsets[7]={480,476,464,520,516,504,524};
    for(unsigned i=0;i<7u;i++)out[i+2u]=((volatile uintptr_t *)modules)[offsets[i]/4u];
    out[9]=((volatile uintptr_t *)platform)[56u/4u];
    out[10]=((volatile uintptr_t *)platform)[244u/4u];
    out[11]=((volatile uintptr_t *)ip)[532u/4u];
    out[12]=((volatile uintptr_t *)platform)[188u/4u];
    portEXIT_CRITICAL(&s_install_mux);return true;
}

void c3_rx_owner_log(void)
{
#if C3_CIS_RE_RX_INSERT_PROBE
    extern void c3_rx_param_probe_insert_log(void);
    c3_rx_param_probe_insert_log();
#endif
#if C3_CIS_RE_RX_PINNED_HELPERS
    ESP_LOGI("c3_rx_owner","pinned helper checks=%" PRIu32 " rejected=%" PRIu32,
        s_helpers_checked,s_helpers_rejected);
#endif
    uintptr_t helpers[13];
    if(helper_snapshot(helpers)) {
        ESP_LOGI("c3_rx_owner","helpers rf4/rf28/module480/476=%08" PRIxPTR "/%08" PRIxPTR "/%08" PRIxPTR "/%08" PRIxPTR,
            helpers[0],helpers[1],helpers[2],helpers[3]);
        ESP_LOGI("c3_rx_owner","helpers module464/520/516/504=%08" PRIxPTR "/%08" PRIxPTR "/%08" PRIxPTR "/%08" PRIxPTR,
            helpers[4],helpers[5],helpers[6],helpers[7]);
        ESP_LOGI("c3_rx_owner","helpers module524/platform56/244/ip532=%08" PRIxPTR "/%08" PRIxPTR "/%08" PRIxPTR "/%08" PRIxPTR,
            helpers[8],helpers[9],helpers[10],helpers[11]);
        ESP_LOGI("c3_rx_owner","helper mapper platform188=%08" PRIxPTR,helpers[12]);
    }
#if C3_CIS_RE_RX_REPLACE_RETIRED_STOP
    ESP_LOGI("c3_rx_owner", "retired stop completed=%" PRIu32 " bad=%" PRIu32
        " mode=%08" PRIx32 "->%08" PRIx32 " control=%08" PRIx32 "->%08" PRIx32,
        s_stopped, s_stop_bad, s_stop_mode_before, s_stop_mode_after,
        s_stop_control_before, s_stop_control_after);
#endif
    ESP_LOGI("c3_rx_owner","constructor step=%" PRIu32,s_constructor_step);
    ESP_LOGI("c3_rx_owner", "static object=%08" PRIxPTR " acquired=%" PRIu32
             " released=%" PRIu32 " rejected=%" PRIu32 " in_use=%u global=%08" PRIxPTR,
             (uintptr_t)s_storage, s_acquired, s_released, s_rejected,
             (unsigned)s_in_use, (uintptr_t)lld_test_env);
    ESP_LOGI("c3_rx_owner", "replacement constructor completed=%" PRIu32 " bad=%" PRIu32,
             s_constructed, s_constructor_bad);
    ESP_LOGI("c3_rx_owner", "replacement cleanup completed=%" PRIu32 " bad=%" PRIu32,
             s_cleaned, s_cleanup_bad);
}

bool c3_rx_owner_idle(void)
{
    return !s_in_use && lld_test_env == NULL;
}
