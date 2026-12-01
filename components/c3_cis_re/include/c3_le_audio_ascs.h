#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define C3_ASCS_MAX_ASES            2u
#define C3_ASCS_MAX_CODEC_CFG       24u
#define C3_ASCS_MAX_META            32u

typedef enum {
    C3_ASCS_STATE_IDLE = 0x00u,
    C3_ASCS_STATE_CODEC_CONFIGURED = 0x01u,
    C3_ASCS_STATE_QOS_CONFIGURED = 0x02u,
    C3_ASCS_STATE_ENABLING = 0x03u,
    C3_ASCS_STATE_STREAMING = 0x04u,
    C3_ASCS_STATE_DISABLING = 0x05u,
    C3_ASCS_STATE_RELEASING = 0x06u,
} c3_ascs_ase_state_t;

typedef enum {
    C3_ASCS_OP_CONFIG_CODEC = 0x01u,
    C3_ASCS_OP_CONFIG_QOS = 0x02u,
    C3_ASCS_OP_ENABLE = 0x03u,
    C3_ASCS_OP_RECEIVER_START_READY = 0x04u,
    C3_ASCS_OP_DISABLE = 0x05u,
    C3_ASCS_OP_RECEIVER_STOP_READY = 0x06u,
    C3_ASCS_OP_UPDATE_METADATA = 0x07u,
    C3_ASCS_OP_RELEASE = 0x08u,
} c3_ascs_opcode_t;

typedef enum {
    C3_ASCS_RSP_SUCCESS = 0x00u,
    C3_ASCS_RSP_UNSUPPORTED_OPCODE = 0x01u,
    C3_ASCS_RSP_INVALID_LENGTH = 0x02u,
    C3_ASCS_RSP_INVALID_ASE_ID = 0x03u,
    C3_ASCS_RSP_INVALID_ASE_SM_TRANSITION = 0x04u,
    C3_ASCS_RSP_INVALID_ASE_DIRECTION = 0x05u,
    C3_ASCS_RSP_INVALID_CFG_PARAM_VALUE = 0x07u,
} c3_ascs_rsp_code_t;

typedef struct {
    uint8_t ase_id; /* 1..2 (Sink) */
    c3_ascs_ase_state_t state;
    uint8_t target_latency;
    uint8_t target_phy;
    uint8_t codec_id[5];
    uint8_t codec_cfg_len;
    uint8_t codec_cfg[C3_ASCS_MAX_CODEC_CFG];
    uint8_t cig_id;
    uint8_t cis_id;
    uint32_t sdu_interval_us;
    uint8_t framing;
    uint8_t phy;
    uint16_t max_sdu;
    uint8_t rtn;
    uint16_t max_latency_ms;
    uint32_t pres_delay_us;
    uint8_t metadata_len;
    uint8_t metadata[C3_ASCS_MAX_META];
} c3_ascs_ase_t;

typedef struct {
    c3_ascs_ase_t ases[C3_ASCS_MAX_ASES];
} c3_ascs_server_t;

void c3_ascs_init(c3_ascs_server_t *srv);
size_t c3_ascs_handle_cp(c3_ascs_server_t *srv,
                         const uint8_t *data,
                         size_t len,
                         uint8_t *rsp_out,
                         size_t rsp_cap,
                         uint8_t *out_changed_mask);
size_t c3_ascs_encode_ase_state(const c3_ascs_server_t *srv,
                                uint8_t ase_index,
                                uint8_t *out,
                                size_t cap);
