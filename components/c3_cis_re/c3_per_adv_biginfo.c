#include "c3_per_adv_biginfo.h"
#include <string.h>

#if defined(ESP_PLATFORM) && defined(__riscv)
#include "esp_attr.h"
#include "esp_memory_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "riscv/csr.h"
#define PA_IRAM IRAM_ATTR
#define PA_DRAM DRAM_ATTR
extern uintptr_t *r_ip_funcs_p;
extern uintptr_t *r_plf_funcs_p;
#else
#define PA_IRAM
#define PA_DRAM
#endif

static PA_DRAM c3_per_adv_biginfo_state_t g_pa_state;
#if defined(ESP_PLATFORM) && defined(__riscv)
static PA_DRAM uintptr_t g_orig_chm_upd;
#endif
static PA_DRAM bool g_pa_installed;

static inline uint32_t read_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static inline void write_u32_le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static inline void patch_enc_offset_and_pcnt(uint8_t ad[C3_PER_ADV_BIGINFO_AD_LEN_ENC],
                                             uint16_t offset,
                                             uint8_t units,
                                             uint64_t pcnt)
{
    /* BIGInfo body starts at ad + 2; bits [14:0] hold offset (14b) + units (1b). */
    uint16_t off_word = (uint16_t)((offset & 0x3fffu) | ((uint16_t)(units & 1u) << 14));
    ad[2] = (uint8_t)(off_word & 0xffu);
    ad[3] = (uint8_t)((ad[3] & 0x80u) | ((off_word >> 8) & 0x7fu));

    /* BIS_Payload_Count (39b) at bits 224..262 => bytes 28..32 of body (ad[30..34]). */
    write_u32_le(ad + 30u, (uint32_t)(pcnt & 0xffffffffu));
    ad[34] = (uint8_t)((ad[34] & 0x80u) | ((uint8_t)(pcnt >> 32) & 0x7fu));
}

uint32_t PA_IRAM c3_per_adv_biginfo_extra_hus(bool encrypted, uint8_t phy)
{
    /* 1 byte = 8 bits; 2M PHY (phy==1) = 4 us/B = 8 HUS/B; 1M PHY (phy==0) = 8 us/B = 16 HUS/B. */
    uint32_t ad_len = encrypted ? C3_PER_ADV_BIGINFO_AD_LEN_ENC : C3_PER_ADV_BIGINFO_AD_LEN_UNENC;
    uint32_t hus_per_byte = (phy == 1u) ? 8u : 16u;
    return ad_len * hus_per_byte;
}

void c3_per_adv_biginfo_init(c3_per_adv_biginfo_state_t *st)
{
    if (st) {
        memset(st, 0, sizeof(*st));
    }
}

bool c3_per_adv_biginfo_set_unenc(c3_per_adv_biginfo_state_t *st,
                                  uint8_t act_id,
                                  const c3_biginfo_t *info,
                                  uint32_t first_big_anchor_hs)
{
    if (!st || !info || act_id >= 10u || info->iso_interval == 0u || info->iso_interval >= 4096u) {
        return false;
    }
    uint8_t tmp[35];
    if (c3_biginfo_encode_ad(info, tmp) != C3_BIGINFO_OK) {
        return false;
    }
    memset(st, 0, sizeof(*st));
    st->enabled = true;
    st->encrypted = false;
    st->act_id = act_id;
    st->info = *info;
    st->next_big_anchor_hs = first_big_anchor_hs & 0x0fffffffu;
    st->next_payload_count = info->payload_count & ((UINT64_C(1) << 39) - 1u);
    return true;
}

bool c3_per_adv_biginfo_set_enc_template(c3_per_adv_biginfo_state_t *st,
                                         uint8_t act_id,
                                         const c3_biginfo_t *base_info,
                                         const uint8_t ad_template[C3_PER_ADV_BIGINFO_AD_LEN_ENC],
                                         uint32_t first_big_anchor_hs)
{
    if (!st || !base_info || !ad_template || act_id >= 10u ||
        base_info->iso_interval == 0u || base_info->iso_interval >= 4096u ||
        ad_template[0] != 0x3au || ad_template[1] != 0x2cu) {
        return false;
    }
    memset(st, 0, sizeof(*st));
    st->enabled = true;
    st->encrypted = true;
    st->act_id = act_id;
    st->info = *base_info;
    memcpy(st->enc_ad_template, ad_template, C3_PER_ADV_BIGINFO_AD_LEN_ENC);
    st->next_big_anchor_hs = first_big_anchor_hs & 0x0fffffffu;
    st->next_payload_count = base_info->payload_count & ((UINT64_C(1) << 39) - 1u);
    return true;
}

void PA_IRAM c3_per_adv_biginfo_set_anchor(c3_per_adv_biginfo_state_t *st,
                                           uint32_t next_big_anchor_hs,
                                           uint64_t next_payload_count)
{
    if (!st) return;
    st->next_big_anchor_hs = next_big_anchor_hs & 0x0fffffffu;
    st->next_payload_count = next_payload_count & ((UINT64_C(1) << 39) - 1u);
}

c3_per_adv_stamp_rc_t PA_IRAM c3_per_adv_biginfo_stamp(
    c3_per_adv_biginfo_state_t *st,
    uint8_t env[96],
    uint16_t txdesc[7],
    uint16_t cs[45],
    uint8_t ext_hdr_buf[C3_PER_ADV_EXT_HDR_EM_STRIDE])
{
    if (!st || !st->enabled || !env || !txdesc || !cs || !ext_hdr_buf) {
        return C3_PA_STAMP_DISABLED;
    }
    if (env[82] != st->act_id) {
        return C3_PA_STAMP_WRONG_ACT;
    }

    const uint32_t pa_tx_hs = read_u32_le(env + 4u);
    const uint8_t chm_upd_ind = env[61];
    const uint8_t phy = env[85];
    const uint8_t chm_acad_off = env[89];
    const uint8_t base_ext_hdr_len = env[90];
    const uint8_t first_pkt_data_len = env[91];

    const uint32_t ad_len = st->encrypted ? C3_PER_ADV_BIGINFO_AD_LEN_ENC
                                          : C3_PER_ADV_BIGINFO_AD_LEN_UNENC;
    const uint32_t chm_bytes = chm_upd_ind ? 9u : 0u;
    /* ext_hdr_buf holds only payload fields (TxPower/AuxPtr/ACAD) — never ExtHdrFlags. */
    const uint32_t buf_off = (uint32_t)chm_acad_off + chm_bytes;
    /* On-air Extended Header length includes the 1-byte ExtHdrFlags synthesized by HW. */
    const uint32_t cur_ota_len = (base_ext_hdr_len == 0u ? 1u : (uint32_t)base_ext_hdr_len) + chm_bytes;
    const uint32_t new_ota_len = cur_ota_len + ad_len;
    const uint32_t new_adv_len = 1u + new_ota_len + (uint32_t)first_pkt_data_len;

    if (new_ota_len > C3_PER_ADV_MAX_EXT_HDR_LEN ||
        buf_off + ad_len > C3_PER_ADV_EXT_HDR_EM_STRIDE) {
        ++st->skipped_chm_budget;
        return C3_PA_STAMP_SKIPPED_HDR_BUDGET;
    }
    if (new_adv_len > C3_PER_ADV_MAX_ADV_LEN) {
        ++st->skipped_advlen_budget;
        return C3_PA_STAMP_SKIPPED_ADVLEN_BUDGET;
    }

    uint32_t anchor = st->next_big_anchor_hs;
    uint64_t pcnt = st->next_payload_count;
    uint16_t offset = 0u;
    uint8_t units = 0u;
    if (!c3_biginfo_compute_offset(pa_tx_hs, &anchor, &pcnt,
                                   st->info.iso_interval, &offset, &units)) {
        ++st->skipped_offset_err;
        return C3_PA_STAMP_SKIPPED_OFFSET;
    }

    if (st->encrypted) {
        uint8_t ad[C3_PER_ADV_BIGINFO_AD_LEN_ENC];
        memcpy(ad, st->enc_ad_template, sizeof(ad));
        patch_enc_offset_and_pcnt(ad, offset, units, pcnt);
        memcpy(ext_hdr_buf + buf_off, ad, sizeof(ad));
    } else {
        c3_biginfo_t live = st->info;
        live.offset = offset;
        live.offset_units = units;
        live.payload_count = pcnt;
        uint8_t ad[C3_PER_ADV_BIGINFO_AD_LEN_UNENC];
        if (c3_biginfo_encode_ad(&live, ad) != C3_BIGINFO_OK) {
            ++st->skipped_encode_err;
            return C3_PA_STAMP_SKIPPED_ENCODE;
        }
        memcpy(ext_hdr_buf + buf_off, ad, sizeof(ad));
    }

    st->next_big_anchor_hs = anchor;
    st->next_payload_count = pcnt;

    /* Commit TXAELENGTH (TXDESC+6[5:0]) and TXADVLEN (TXDESC+2[15:8]). */
    txdesc[3] = (uint16_t)((txdesc[3] & ~0x003fu) | (uint16_t)new_ota_len);
    txdesc[1] = (uint16_t)((txdesc[1] & 0x00ffu) | ((uint16_t)new_adv_len << 8));

    /* Idempotent reservation update: re-snapshot whenever ROM rebuilds env+16 / CS+32. */
    uint32_t cur_dur = read_u32_le(env + 16u);
    uint16_t cur_slots = cs[16];
    uint32_t extra_hus = c3_per_adv_biginfo_extra_hus(st->encrypted, phy);
    if (!st->dur_valid || cur_dur != st->last_stamped_dur_hus) {
        st->base_dur_hus = cur_dur;
    }
    if (!st->dur_valid || cur_slots != st->last_stamped_max_evt_slots) {
        st->base_max_evt_slots = cur_slots;
    }
    uint32_t target_dur = st->base_dur_hus + extra_hus;
    uint16_t extra_slots = (uint16_t)((extra_hus + 1249u) / 1250u);
    uint16_t target_slots = (uint16_t)(st->base_max_evt_slots + extra_slots);
    write_u32_le(env + 16u, target_dur);
    cs[16] = target_slots;
    st->last_stamped_dur_hus = target_dur;
    st->last_stamped_max_evt_slots = target_slots;
    st->dur_valid = true;

    st->last_ota_ext_hdr_len = new_ota_len;
    st->last_ota_adv_len = new_adv_len;
    ++st->injected;
    return C3_PA_STAMP_OK;
}

#if defined(ESP_PLATFORM) && defined(__riscv)
static inline void *PA_IRAM em_map(uint16_t em_off)
{
    typedef void *(*emi_map_fn_t)(uint16_t);
    emi_map_fn_t fn = (emi_map_fn_t)r_plf_funcs_p[188u / 4u];
    return fn(em_off);
}

static void PA_IRAM per_adv_chm_upd_hook(uint8_t *env)
{
    typedef void (*chm_upd_fn_t)(uint8_t *);
    if (g_orig_chm_upd) {
        ((chm_upd_fn_t)g_orig_chm_upd)(env);
    }
    if (!g_pa_state.enabled || !env || env[82] != g_pa_state.act_id) {
        return;
    }
    uint8_t act_id = env[82];
    if (act_id >= 10u) {
        return;
    }
    uint16_t txdesc_off = (uint16_t)(C3_PER_ADV_TXDESC_EM_BASE +
                                     (uint16_t)act_id * C3_PER_ADV_TXDESC_PER_ACT * C3_PER_ADV_TXDESC_STRIDE);
    uint16_t cs_off = (uint16_t)(C3_PER_ADV_CS_EM_BASE + (uint16_t)act_id * C3_PER_ADV_CS_STRIDE);
    uint16_t *txdesc = (uint16_t *)em_map(txdesc_off);
    uint16_t *cs = (uint16_t *)em_map(cs_off);
    if (!txdesc || !cs) {
        return;
    }
    uint16_t ext_hdr_em = txdesc[6];
    bool fill_ptr = (ext_hdr_em == 0u);
    if (fill_ptr) {
        ext_hdr_em = (uint16_t)(C3_PER_ADV_EXT_HDR_EM_BASE +
                                (uint16_t)act_id * C3_PER_ADV_EXT_HDR_EM_STRIDE);
    }
    uint8_t *ext_hdr_buf = (uint8_t *)em_map(ext_hdr_em);
    if (!ext_hdr_buf) {
        return;
    }
    if (c3_per_adv_biginfo_stamp(&g_pa_state, env, txdesc, cs, ext_hdr_buf) == C3_PA_STAMP_OK &&
        fill_ptr) {
        txdesc[6] = ext_hdr_em;
    }
}

bool c3_per_adv_biginfo_install(void)
{
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) {
        return false;
    }
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    bool ok = false;
    if (g_pa_installed) {
        ok = (r_ip_funcs_p[C3_PER_ADV_CHM_UPD_IP_OFF / 4u] == (uintptr_t)per_adv_chm_upd_hook);
    } else if (esp_ptr_in_dram(r_ip_funcs_p) &&
               r_ip_funcs_p[C3_PER_ADV_CHM_UPD_IP_OFF / 4u] == C3_PER_ADV_CHM_UPD_STOCK_TRAMPOLINE) {
        g_orig_chm_upd = r_ip_funcs_p[C3_PER_ADV_CHM_UPD_IP_OFF / 4u];
        r_ip_funcs_p[C3_PER_ADV_CHM_UPD_IP_OFF / 4u] = (uintptr_t)per_adv_chm_upd_hook;
        __asm__ volatile("fence rw, rw" ::: "memory");
        g_pa_installed = true;
        ok = true;
    }
    __asm__ volatile("" ::: "memory");
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    return ok;
}

bool c3_per_adv_biginfo_uninstall(void)
{
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) {
        return false;
    }
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    __asm__ volatile("" ::: "memory");
    bool ok = true;
    if (g_pa_installed) {
        if (r_ip_funcs_p[C3_PER_ADV_CHM_UPD_IP_OFF / 4u] == (uintptr_t)per_adv_chm_upd_hook &&
            g_orig_chm_upd == C3_PER_ADV_CHM_UPD_STOCK_TRAMPOLINE) {
            r_ip_funcs_p[C3_PER_ADV_CHM_UPD_IP_OFF / 4u] = g_orig_chm_upd;
            __asm__ volatile("fence rw, rw" ::: "memory");
            g_orig_chm_upd = 0u;
            g_pa_installed = false;
            g_pa_state.enabled = false;
        } else {
            ok = false;
        }
    }
    __asm__ volatile("" ::: "memory");
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    return ok;
}

bool c3_per_adv_biginfo_is_installed(void)
{
    return g_pa_installed;
}

bool c3_per_adv_biginfo_configure_unenc(uint8_t act_id,
                                        const c3_biginfo_t *info,
                                        uint32_t first_big_anchor_hs)
{
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    bool ok = c3_per_adv_biginfo_set_unenc(&g_pa_state, act_id, info, first_big_anchor_hs);
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    return ok;
}

bool c3_per_adv_biginfo_configure_enc(uint8_t act_id,
                                      const c3_biginfo_t *base_info,
                                      const uint8_t ad_template[C3_PER_ADV_BIGINFO_AD_LEN_ENC],
                                      uint32_t first_big_anchor_hs)
{
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    bool ok = c3_per_adv_biginfo_set_enc_template(&g_pa_state, act_id, base_info,
                                                  ad_template, first_big_anchor_hs);
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
    return ok;
}

void c3_per_adv_biginfo_disable(void)
{
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    g_pa_state.enabled = false;
    g_pa_state.dur_valid = false;
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
}

void c3_per_adv_biginfo_update_anchor(uint32_t next_big_anchor_hs,
                                      uint64_t next_payload_count)
{
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    c3_per_adv_biginfo_set_anchor(&g_pa_state, next_big_anchor_hs, next_payload_count);
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
}

void c3_per_adv_biginfo_get_state(c3_per_adv_biginfo_state_t *out)
{
    if (!out) return;
    unsigned saved = RV_CLEAR_CSR(mstatus, MSTATUS_MIE);
    *out = g_pa_state;
    RV_SET_CSR(mstatus, saved & MSTATUS_MIE);
}
#else
bool c3_per_adv_biginfo_install(void)
{
    g_pa_installed = true;
    return true;
}

bool c3_per_adv_biginfo_uninstall(void)
{
    g_pa_installed = false;
    g_pa_state.enabled = false;
    return true;
}

bool c3_per_adv_biginfo_is_installed(void)
{
    return g_pa_installed;
}

bool c3_per_adv_biginfo_configure_unenc(uint8_t act_id,
                                        const c3_biginfo_t *info,
                                        uint32_t first_big_anchor_hs)
{
    return c3_per_adv_biginfo_set_unenc(&g_pa_state, act_id, info, first_big_anchor_hs);
}

bool c3_per_adv_biginfo_configure_enc(uint8_t act_id,
                                      const c3_biginfo_t *base_info,
                                      const uint8_t ad_template[C3_PER_ADV_BIGINFO_AD_LEN_ENC],
                                      uint32_t first_big_anchor_hs)
{
    return c3_per_adv_biginfo_set_enc_template(&g_pa_state, act_id, base_info,
                                                  ad_template, first_big_anchor_hs);
}

void c3_per_adv_biginfo_disable(void)
{
    g_pa_state.enabled = false;
    g_pa_state.dur_valid = false;
}

void c3_per_adv_biginfo_update_anchor(uint32_t next_big_anchor_hs,
                                      uint64_t next_payload_count)
{
    c3_per_adv_biginfo_set_anchor(&g_pa_state, next_big_anchor_hs, next_payload_count);
}

void c3_per_adv_biginfo_get_state(c3_per_adv_biginfo_state_t *out)
{
    if (out) {
        *out = g_pa_state;
    }
}
#endif
