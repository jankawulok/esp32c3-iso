#include "c3_i154_mac.h"
#include <string.h>

#if defined(ESP_PLATFORM)
#include "esp_attr.h"
#define MAC_IRAM IRAM_ATTR
#else
#define MAC_IRAM
#endif

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

void c3_i154_mac_init(c3_i154_mac_t *mac)
{
    if (!mac) return;
    memset(mac, 0, sizeof(*mac));
    mac->channel = C3_I154_DEFAULT_CHANNEL;
    for (unsigned i = 0u; i < 16u; ++i) {
        mac->txpower_table[i] = C3_I154_DEFAULT_TXPWR_DBM;
    }
    mac->panid = 0xffffu;
    mac->short_addr = 0xffffu;
    mac->ack_timeout_us = C3_I154_DEFAULT_ACK_TIMEOUT;
    mac->cca_mode = 1u; /* ESP_IEEE802154_CCA_MODE_ED */
    mac->cca_threshold_dbm = C3_I154_DEFAULT_CCA_THRESH;
    mac->pending_mode = 0u; /* ESP_IEEE802154_AUTO_PENDING_DISABLE */
    /* Verified OTA against live Zigbee2MQTT ch 11 (2405 MHz) on C3 v0.4 (2026-12-29):
     * NEG_DF (AA 0xB9B3AF70) matches standard IEEE 802.15.4 half-sine O-QPSK. */
    mac->polarity = C3_I154_POLARITY_NEG_DF;
}

int c3_i154_mac_add_pending(c3_i154_mac_t *mac, const uint8_t *addr, bool is_short)
{
    if (!mac || !addr) return -1;
    if (is_short) {
        uint16_t s = read_le16(addr);
        for (unsigned i = 0u; i < C3_I154_PENDING_SHORT_MAX; ++i) {
            if (mac->pending_short_used[i] && mac->pending_short[i] == s) return 0;
        }
        for (unsigned i = 0u; i < C3_I154_PENDING_SHORT_MAX; ++i) {
            if (!mac->pending_short_used[i]) {
                mac->pending_short[i] = s;
                mac->pending_short_used[i] = 1u;
                return 0;
            }
        }
        return -2;
    } else {
        for (unsigned i = 0u; i < C3_I154_PENDING_EXT_MAX; ++i) {
            if (mac->pending_ext_used[i] && memcmp(mac->pending_ext[i], addr, 8u) == 0) return 0;
        }
        for (unsigned i = 0u; i < C3_I154_PENDING_EXT_MAX; ++i) {
            if (!mac->pending_ext_used[i]) {
                memcpy(mac->pending_ext[i], addr, 8u);
                mac->pending_ext_used[i] = 1u;
                return 0;
            }
        }
        return -2;
    }
}

int c3_i154_mac_clear_pending(c3_i154_mac_t *mac, const uint8_t *addr, bool is_short)
{
    if (!mac || !addr) return -1;
    if (is_short) {
        uint16_t s = read_le16(addr);
        for (unsigned i = 0u; i < C3_I154_PENDING_SHORT_MAX; ++i) {
            if (mac->pending_short_used[i] && mac->pending_short[i] == s) {
                mac->pending_short_used[i] = 0u;
                mac->pending_short[i] = 0u;
                return 0;
            }
        }
        return -3;
    } else {
        for (unsigned i = 0u; i < C3_I154_PENDING_EXT_MAX; ++i) {
            if (mac->pending_ext_used[i] && memcmp(mac->pending_ext[i], addr, 8u) == 0) {
                mac->pending_ext_used[i] = 0u;
                memset(mac->pending_ext[i], 0, 8u);
                return 0;
            }
        }
        return -3;
    }
}

void c3_i154_mac_reset_pending(c3_i154_mac_t *mac, bool is_short)
{
    if (!mac) return;
    if (is_short) {
        memset(mac->pending_short, 0, sizeof(mac->pending_short));
        memset(mac->pending_short_used, 0, sizeof(mac->pending_short_used));
    } else {
        memset(mac->pending_ext, 0, sizeof(mac->pending_ext));
        memset(mac->pending_ext_used, 0, sizeof(mac->pending_ext_used));
    }
}

bool MAC_IRAM c3_i154_mac_match_pending_short(const c3_i154_mac_t *mac, uint16_t addr)
{
    if (!mac) return false;
    for (unsigned i = 0u; i < C3_I154_PENDING_SHORT_MAX; ++i) {
        if (mac->pending_short_used[i] && mac->pending_short[i] == addr) return true;
    }
    return false;
}

bool MAC_IRAM c3_i154_mac_match_pending_ext(const c3_i154_mac_t *mac, const uint8_t addr[8])
{
    if (!mac || !addr) return false;
    for (unsigned i = 0u; i < C3_I154_PENDING_EXT_MAX; ++i) {
        if (mac->pending_ext_used[i] && memcmp(mac->pending_ext[i], addr, 8u) == 0) return true;
    }
    return false;
}

uint8_t *MAC_IRAM c3_i154_mac_rx_alloc(c3_i154_mac_t *mac)
{
    if (!mac) return NULL;
    uint32_t cur = __atomic_load_n(&mac->rx_in_use, __ATOMIC_ACQUIRE);
    for (;;) {
        unsigned free_idx = C3_I154_RX_POOL_SLOTS;
        for (unsigned i = 0u; i < C3_I154_RX_POOL_SLOTS; ++i) {
            if ((cur & (1u << i)) == 0u) {
                free_idx = i;
                break;
            }
        }
        if (free_idx >= C3_I154_RX_POOL_SLOTS) {
            return NULL;
        }
        uint32_t next = cur | (1u << free_idx);
        if (__atomic_compare_exchange_n(&mac->rx_in_use, &cur, next, false,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return mac->rx_pool[free_idx];
        }
    }
}

bool MAC_IRAM c3_i154_mac_rx_release(c3_i154_mac_t *mac, const uint8_t *frame)
{
    if (!mac || !frame) return false;
    for (unsigned i = 0u; i < C3_I154_RX_POOL_SLOTS; ++i) {
        if (frame == mac->rx_pool[i]) {
            uint32_t bit = 1u << i;
            uint32_t cur = __atomic_load_n(&mac->rx_in_use, __ATOMIC_ACQUIRE);
            for (;;) {
                if ((cur & bit) == 0u) return false;
                uint32_t next = cur & ~bit;
                if (__atomic_compare_exchange_n(&mac->rx_in_use, &cur, next, false,
                                                __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                    return true;
                }
            }
        }
    }
    return false;
}

unsigned MAC_IRAM c3_i154_mac_rx_in_use_count(const c3_i154_mac_t *mac)
{
    if (!mac) return 0u;
    return (unsigned)__builtin_popcount(__atomic_load_n(&mac->rx_in_use, __ATOMIC_RELAXED));
}

bool MAC_IRAM c3_i154_mac_filter_frame(const c3_i154_mac_t *mac,
                                       const uint8_t *frame,
                                       bool *out_pending)
{
    if (out_pending) *out_pending = false;
    if (!mac || !frame) return false;
    uint8_t psdu_len = frame[0];
    if (psdu_len < C3_I154_PHY_MIN_PSDU || psdu_len > C3_I154_PHY_MAX_PSDU) return false;
    if (mac->promiscuous) return true;

    const uint8_t *p = &frame[1];
    size_t hdr_avail = (size_t)psdu_len - C3_I154_PHY_FCS_BYTES;
    if (hdr_avail < 2u) return false;

    uint16_t fcf = read_le16(p);
    uint8_t frame_type = (uint8_t)(fcf & 0x07u);
    bool pan_comp = ((fcf >> 6) & 1u) != 0u;
    bool seq_suppress = ((fcf >> 8) & 1u) != 0u;
    uint8_t dst_mode = (uint8_t)((fcf >> 10) & 0x03u);
    uint8_t frame_ver = (uint8_t)((fcf >> 12) & 0x03u);
    uint8_t src_mode = (uint8_t)((fcf >> 14) & 0x03u);

    /* Reserved frame type or unsupported addr mode. */
    if (frame_type >= 4u || dst_mode == 1u || src_mode == 1u) return false;

    size_t off = 2u;
    if (!seq_suppress) {
        if (off + 1u > hdr_avail) return false;
        ++off;
    }

    /* Beacon frames are always accepted when not filtered out by invalid MHR. */
    if (frame_type == 0u) return true;

    /* ACK frames pass if promiscuous; in non-promiscuous filter allow normal receive. */
    if (frame_type == 2u) return true;

    bool has_dst_pan = false;
    bool has_src_pan = false;
    if (frame_ver < 2u) {
        if (dst_mode != 0u) has_dst_pan = true;
        if (src_mode != 0u && !pan_comp) has_src_pan = true;
    } else {
        /* 802.15.4-2015 PAN ID compression rules (simplified standard cases). */
        if (dst_mode != 0u && src_mode != 0u) {
            has_dst_pan = true;
            has_src_pan = !pan_comp;
        } else if (dst_mode != 0u) {
            has_dst_pan = !pan_comp;
        } else if (src_mode != 0u) {
            has_src_pan = !pan_comp;
        }
    }

    uint16_t dst_pan = 0xffffu;
    bool dst_pan_ok = true;
    if (has_dst_pan) {
        if (off + 2u > hdr_avail) return false;
        dst_pan = read_le16(&p[off]);
        off += 2u;
        if (dst_pan != 0xffffu && mac->panid != 0xffffu && dst_pan != mac->panid) {
            dst_pan_ok = false;
        }
    }

    bool dst_addr_ok = false;
    if (dst_mode == 0u) {
        /* No destination address: accepted only if coordinator. */
        dst_addr_ok = mac->coordinator;
    } else if (dst_mode == 2u) {
        if (off + 2u > hdr_avail) return false;
        uint16_t dst_short = read_le16(&p[off]);
        off += 2u;
        dst_addr_ok = (dst_short == 0xffffu) || (dst_short == mac->short_addr);
    } else {
        if (off + 8u > hdr_avail) return false;
        dst_addr_ok = (memcmp(&p[off], mac->ext_addr, 8u) == 0);
        off += 8u;
    }

    if (!dst_pan_ok || !dst_addr_ok) return false;

    if (has_src_pan) {
        if (off + 2u > hdr_avail) return false;
        off += 2u;
    }

    bool pending = false;
    if (src_mode == 2u) {
        if (off + 2u > hdr_avail) return false;
        uint16_t src_short = read_le16(&p[off]);
        pending = c3_i154_mac_match_pending_short(mac, src_short);
    } else if (src_mode == 3u) {
        if (off + 8u > hdr_avail) return false;
        pending = c3_i154_mac_match_pending_ext(mac, &p[off]);
    }
    if (out_pending) *out_pending = pending;
    return true;
}
