#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Bluetooth SIG LE Audio / DIS UUIDs */
#define C3_LE_AUDIO_UUID_DIS                0x180Au
#define C3_LE_AUDIO_UUID_VCS                0x1844u
#define C3_LE_AUDIO_UUID_BASS               0x184Fu
#define C3_LE_AUDIO_UUID_PACS               0x1850u
#define C3_LE_AUDIO_UUID_CAS                0x1853u
#define C3_LE_AUDIO_UUID_TMAS               0x1855u

#define C3_LE_AUDIO_UUID_MODEL_NUM          0x2A24u
#define C3_LE_AUDIO_UUID_FW_REV             0x2A26u
#define C3_LE_AUDIO_UUID_MFR_NAME           0x2A29u
#define C3_LE_AUDIO_UUID_TMAP_ROLE          0x2B51u
#define C3_LE_AUDIO_UUID_VCS_STATE          0x2B7Du
#define C3_LE_AUDIO_UUID_VCS_CONTROL        0x2B7Eu
#define C3_LE_AUDIO_UUID_VCS_FLAGS          0x2B7Fu
#define C3_LE_AUDIO_UUID_BASS_CP            0x2BC7u
#define C3_LE_AUDIO_UUID_BASS_RECV_STATE    0x2BC8u
#define C3_LE_AUDIO_UUID_PACS_SNK           0x2BC9u
#define C3_LE_AUDIO_UUID_PACS_SNK_LOC       0x2BCAu
#define C3_LE_AUDIO_UUID_PACS_AVAIL_CTX     0x2BCDu
#define C3_LE_AUDIO_UUID_PACS_SUPP_CTX      0x2BCEu

#define C3_LE_AUDIO_APPEARANCE_SPEAKER      0x0841u
#define C3_LE_AUDIO_TMAP_ROLE_BMR           0x0020u

/* ATT application / common error codes */
#define C3_LE_AUDIO_ATT_ERR_INVALID_LEN     0x0Du
#define C3_LE_AUDIO_VCS_ERR_INVALID_CNT     0x80u
#define C3_LE_AUDIO_VCS_ERR_BAD_OPCODE      0x81u
#define C3_LE_AUDIO_BASS_ERR_BAD_OPCODE     0x80u
#define C3_LE_AUDIO_BASS_ERR_BAD_SRC_ID     0x81u

#define C3_LE_AUDIO_BASS_MAX_SLOTS          2u
#define C3_LE_AUDIO_BASS_MAX_META           64u
#define C3_LE_AUDIO_BASS_NO_PREF            0xFFFFFFFFu
#define C3_LE_AUDIO_BASS_RECV_STATE_MAX     (31u + 5u + C3_LE_AUDIO_BASS_MAX_META)

typedef enum {
    C3_LE_AUDIO_BASS_PA_NOT_SYNCED = 0u,
    C3_LE_AUDIO_BASS_PA_INFO_REQ = 1u,
    C3_LE_AUDIO_BASS_PA_SYNCED = 2u,
    C3_LE_AUDIO_BASS_PA_FAILED = 3u,
    C3_LE_AUDIO_BASS_PA_NO_PAST = 4u,
} c3_le_audio_bass_pa_state_t;

typedef enum {
    C3_LE_AUDIO_BASS_ENC_NONE = 0u,
    C3_LE_AUDIO_BASS_ENC_BCODE_REQ = 1u,
    C3_LE_AUDIO_BASS_ENC_DECRYPTING = 2u,
    C3_LE_AUDIO_BASS_ENC_BAD_CODE = 3u,
} c3_le_audio_bass_enc_state_t;

typedef enum {
    C3_LE_AUDIO_BASS_ACTION_NONE = 0,
    C3_LE_AUDIO_BASS_ACTION_SYNC_REQUESTED,
    C3_LE_AUDIO_BASS_ACTION_STOP_REQUESTED,
    C3_LE_AUDIO_BASS_ACTION_BCODE_UPDATED,
    C3_LE_AUDIO_BASS_ACTION_SOURCE_REMOVED,
} c3_le_audio_bass_action_t;

typedef struct {
    uint8_t volume;
    uint8_t mute;
    uint8_t change_counter;
    uint8_t step;
    uint8_t flags;
} c3_le_audio_vcs_state_t;

typedef struct {
    bool occupied;
    uint8_t src_id;
    uint8_t addr_type;
    uint8_t addr[6];
    uint8_t adv_sid;
    uint32_t broadcast_id;
    uint8_t pa_sync_req;
    uint8_t pa_sync_state;
    uint8_t big_enc_state;
    bool has_bcode;
    uint8_t bcode[16];
    uint8_t bad_code[16];
    uint8_t num_subgroups;
    uint32_t bis_sync_req;
    uint32_t bis_sync_state;
    uint8_t metadata_len;
    uint8_t metadata[C3_LE_AUDIO_BASS_MAX_META];
} c3_le_audio_bass_slot_t;

typedef struct {
    bool scanning_remote;
    c3_le_audio_bass_slot_t slots[C3_LE_AUDIO_BASS_MAX_SLOTS];
} c3_le_audio_bass_t;

void c3_le_audio_vcs_init(c3_le_audio_vcs_state_t *vcs, uint8_t initial_volume, uint8_t step);
uint8_t c3_le_audio_vcs_handle_cp(c3_le_audio_vcs_state_t *vcs,
                                  const uint8_t *data,
                                  size_t len,
                                  bool *out_changed);
void c3_le_audio_vcs_encode_state(const c3_le_audio_vcs_state_t *vcs, uint8_t out[3]);

void c3_le_audio_bass_init(c3_le_audio_bass_t *bass);
uint8_t c3_le_audio_bass_handle_cp(c3_le_audio_bass_t *bass,
                                   const uint8_t *data,
                                   size_t len,
                                   c3_le_audio_bass_action_t *out_action,
                                   uint8_t *out_slot);
size_t c3_le_audio_bass_encode_recv_state(const c3_le_audio_bass_t *bass,
                                          uint8_t slot,
                                          uint8_t *out,
                                          size_t cap);
bool c3_le_audio_bass_set_state(c3_le_audio_bass_t *bass,
                                uint8_t slot,
                                uint8_t pa_sync_state,
                                uint8_t big_enc_state,
                                uint32_t bis_sync_state);
bool c3_le_audio_bass_set_bad_code(c3_le_audio_bass_t *bass,
                                   uint8_t slot,
                                   const uint8_t bad_code[16]);
uint32_t c3_le_audio_bass_resolve_bis_bitfield(uint32_t bis_sync_req,
                                               uint8_t num_bis_avail,
                                               uint8_t max_channels,
                                               uint8_t *out_num_bis);

const uint8_t *c3_le_audio_pacs_sink_pac(size_t *out_len);
const uint8_t *c3_le_audio_pacs_sink_locations(size_t *out_len);
const uint8_t *c3_le_audio_pacs_contexts(size_t *out_len);
const uint8_t *c3_le_audio_tmas_role_bytes(size_t *out_len);
