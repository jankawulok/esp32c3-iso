#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * BLE 5.2+ CIS AES-CCM-128 Crypto (Core Spec Vol 6 Part E §2.2).
 *
 * Verified bit-for-bit on ESP32-C3 rev v0.4 HW-AES peripheral against Python
 * cryptography.AESCCM (docs/reverse_engineering/cis_feasibility_audit.md §8.2):
 *   - SK in EM_BLE_CS[link_id]+44..59 is already NIST FIPS-197 MSByte-first
 *     (reversed by ROM r_lld_con_enc_key_load 0x4001cc92).
 *   - IV_ACL in EM_BLE_CS[link_id]+60..67 is BLE LSByte-first (IVm || IVs).
 *   - IV_CIS[0..3] = IV_ACL[0..3] ^ CIS_AA_le[0..3]; IV_CIS[4..7] = IV_ACL[4..7].
 *   - Nonce (13B): 39-bit cisPayloadCounter (LE) | (dir_c_to_p << 39) || IV_CIS.
 *   - AAD (1B): header_byte0 & 0xA3 (masks NESN[2], SN[3], CIE[4], NPI[6]).
 *   - Zero-length PDUs (CIS Null / empty) are not encrypted and carry no MIC.
 *
 * Must run in task context (never ISR). Uses ESP32-C3 HW-AES (~52.5 us @ 120B)
 * on target and TinyCrypt AES-128 on host.
 */

#define C3_CIS_CRYPTO_MAX_PLAIN 247u
#define C3_CIS_CRYPTO_MIC_LEN   4u
#define C3_CIS_CRYPTO_AAD_MASK  0xa3u

typedef struct {
    uint8_t key[16];
    uint8_t iv[8];
    uint8_t scratch[C3_CIS_CRYPTO_MAX_PLAIN];
    bool ready;
} c3_cis_crypto_t;

bool c3_cis_crypto_init(c3_cis_crypto_t *ctx,
                        const uint8_t sk_msb[16],
                        const uint8_t iv_acl_le[8],
                        uint32_t cis_aa);

void c3_cis_crypto_clear(c3_cis_crypto_t *ctx);

bool c3_cis_crypto_encrypt(c3_cis_crypto_t *ctx,
                           uint64_t payload_counter,
                           bool dir_c_to_p,
                           uint8_t header_byte0,
                           const uint8_t *plain,
                           size_t plain_len,
                           uint8_t *out,
                           size_t out_capacity,
                           size_t *out_len);

bool c3_cis_crypto_decrypt(c3_cis_crypto_t *ctx,
                           uint64_t payload_counter,
                           bool dir_c_to_p,
                           uint8_t header_byte0,
                           const uint8_t *wire,
                           size_t wire_len,
                           uint8_t *out,
                           size_t out_capacity,
                           size_t *out_len);

/* Read ACL session key (NIST MSByte-first), IV_ACL (BLE LSByte-first), and
 * encryption state directly from EM_BLE_CS[link_id] on ESP32-C3.
 * Returns false on host or if link_id is invalid/unmapped. */
bool c3_cis_crypto_read_acl_cs(uint8_t link_id,
                               uint8_t sk_msb[16],
                               uint8_t iv_acl_le[8],
                               bool *out_encrypted);
