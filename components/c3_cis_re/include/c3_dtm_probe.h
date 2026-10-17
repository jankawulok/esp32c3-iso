#pragma once
/* Task-only logging of the optional four-record DTM ring after test stop. */
void c3_dtm_probe_log(void);
#define C3_DTM_WIRE_BYTES 204u
#include <stdbool.h>
/* Fixed-quota copied payload latch, not a CRC/CIS validity verdict. */
bool c3_dtm_probe_payload_seen(void);

/* One normal-task consumer; bounded fixed-buffer diagnostic delivery. */
void c3_dtm_probe_drain(void);

#include <stdint.h>
/* Diagnostic copied payload, not ISO SDU. Called only by the draining task.
 * Timestamp is controller observation time, not a recovered on-air timestamp.
 * Pointer lifetime ends when callback returns. Configure before RX starts.
 * Low descriptor flags alone do not prove CRC/MIC or CIS validity. */
/* BIS metadata: component scheduled counter and estimated BIG anchor in
 * controller coarse/fine units. uncertainty_hus is BIGOffset quantization;
 * it does not bound all RF timestamp error. Not yet an ISOAL SDU reference. */
typedef void (*c3_dtm_payload_fn)(const uint8_t *payload, unsigned length,
                                uint32_t event, uint32_t coarse, uint32_t fine,
                                uint8_t raw_header, uint16_t bis_counter,
                                uint32_t anchor_coarse, uint32_t anchor_fine,
                                uint16_t uncertainty_hus, uint8_t subevent, void *context);
void c3_dtm_probe_set_sink(c3_dtm_payload_fn sink, void *context);

/* Task-only snapshot: recovered pool size at p_ble_util_buf_env+440. */
unsigned c3_dtm_probe_prepare_payload_capacity(void);
/* Preparation only, before RX: reserve copy capacity for200 ciphertext bytes
 * plus4 MIC bytes. Native pool must cover204. Does not enable encryption or
 * certify that descriptor length/buffer contain MIC; hardware gate required. */
unsigned c3_dtm_probe_prepare_encrypted_wire_capacity(void);

/* Validated native RX capacity; fixed component copy limit remains separate. */
unsigned c3_dtm_probe_native_payload_capacity(void);

/* Scheduled identity, borrowed only during the serialized task sink callback. */
uint8_t c3_dtm_probe_current_bis(void);
uint8_t c3_dtm_probe_current_copy(void);

#if C3_CIS_RE_DUAL_RECORD_BASE == 2
/* Single normal drain-task counter, not a controller ABI. */
uint32_t c3_dtm_probe_record8_payloads(void);
#endif
