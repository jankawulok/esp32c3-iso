#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Bluetooth SIG LE Audio UUIDs */
#define LE_AUDIO_UUID_VCS               0x1844u
#define LE_AUDIO_UUID_BASS              0x184Fu
#define LE_AUDIO_UUID_PACS              0x1850u
#define LE_AUDIO_UUID_CAS               0x1853u
#define LE_AUDIO_UUID_TMAS              0x1855u

#define LE_AUDIO_UUID_TMAP_ROLE         0x2B51u
#define LE_AUDIO_UUID_VCS_STATE         0x2B7Du
#define LE_AUDIO_UUID_VCS_CONTROL       0x2B7Eu
#define LE_AUDIO_UUID_VCS_FLAGS         0x2B7Fu
#define LE_AUDIO_UUID_BASS_CP           0x2BC7u
#define LE_AUDIO_UUID_BASS_RECV_STATE   0x2BC8u
#define LE_AUDIO_UUID_PACS_SNK          0x2BC9u
#define LE_AUDIO_UUID_PACS_SNK_LOC      0x2BCAu
#define LE_AUDIO_UUID_PACS_AVAIL_CTX    0x2BCDu
#define LE_AUDIO_UUID_PACS_SUPP_CTX     0x2BCEu

#define LE_AUDIO_APPEARANCE_SPEAKER     0x0841u
#define LE_AUDIO_TMAP_ROLE_BMR          0x0020u

/* ATT application / common error codes */
#define LE_AUDIO_ATT_ERR_INVALID_LEN    0x0Du
#define LE_AUDIO_VCS_ERR_INVALID_CNT    0x80u
#define LE_AUDIO_VCS_ERR_BAD_OPCODE     0x81u
#define LE_AUDIO_BASS_ERR_BAD_OPCODE    0x80u
#define LE_AUDIO_BASS_ERR_BAD_SRC_ID    0x81u

typedef enum {
    LE_AUDIO_BASS_PA_NOT_SYNCED = 0u,
    LE_AUDIO_BASS_PA_INFO_REQ = 1u,
    LE_AUDIO_BASS_PA_SYNCED = 2u,
    LE_AUDIO_BASS_PA_FAILED = 3u,
    LE_AUDIO_BASS_PA_NO_PAST = 4u,
} le_audio_bass_pa_state_t;

typedef enum {
    LE_AUDIO_BASS_ENC_NONE = 0u,
    LE_AUDIO_BASS_ENC_BCODE_REQ = 1u,
    LE_AUDIO_BASS_ENC_DECRYPTING = 2u,
    LE_AUDIO_BASS_ENC_BAD_CODE = 3u,
} le_audio_bass_enc_state_t;

typedef enum {
    LE_AUDIO_BASS_ACTION_NONE = 0,
    LE_AUDIO_BASS_ACTION_SYNC_REQUESTED,
    LE_AUDIO_BASS_ACTION_STOP_REQUESTED,
    LE_AUDIO_BASS_ACTION_BCODE_UPDATED,
    LE_AUDIO_BASS_ACTION_SOURCE_REMOVED,
} le_audio_bass_action_t;

typedef struct {
    uint8_t volume;
    uint8_t mute;
    uint8_t change_counter;
    uint8_t step;
    uint8_t flags;
} le_audio_vcs_state_t;

typedef struct {
    bool occupied;
    bool scanning_remote;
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
    uint8_t num_subgroups;
    uint32_t bis_sync_req;
    uint32_t bis_sync_state;
} le_audio_bass_state_t;

void le_audio_vcs_init(le_audio_vcs_state_t *vcs, uint8_t initial_volume, uint8_t step);
uint8_t le_audio_vcs_handle_cp(le_audio_vcs_state_t *vcs,
                               const uint8_t *data,
                               size_t len,
                               bool *out_changed);
void le_audio_vcs_encode_state(const le_audio_vcs_state_t *vcs, uint8_t out[3]);

void le_audio_bass_init(le_audio_bass_state_t *bass);
uint8_t le_audio_bass_handle_cp(le_audio_bass_state_t *bass,
                                const uint8_t *data,
                                size_t len,
                                le_audio_bass_action_t *out_action);
size_t le_audio_bass_encode_recv_state(const le_audio_bass_state_t *bass,
                                       uint8_t *out,
                                       size_t cap);

const uint8_t *le_audio_pacs_sink_pac(size_t *out_len);
const uint8_t *le_audio_pacs_sink_locations(size_t *out_len);
const uint8_t *le_audio_pacs_contexts(size_t *out_len);
const uint8_t *le_audio_tmas_role_bytes(size_t *out_len);
