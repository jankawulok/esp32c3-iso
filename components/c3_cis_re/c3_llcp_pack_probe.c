#include "c3_llcp_pack_source.h"

#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

/* Raw register ABI, recovered from ROM prologue, stores and sender call site.
 * The return and bound are full register values; narrower source-language
 * types are not claimed. Evidence: notes/llcp_pack_source.md. */
extern uint32_t r_co_util_pack(void *destination, const void *source,
                               uint16_t *output_length, uint32_t source_bound,
                               const char *format);

void c3_llcp_pack_probe_run(void)
{
    static _Alignas(4) uint8_t source[48];
    static uint8_t guarded_output[13];
    static uint16_t guarded_length[3];
    const c3_cis_rsp_params_t params = {0x123456u, 0xabcdefu, 0x789au};
    const uint8_t expected[9] = {
        0x20, 0x56, 0x34, 0x12, 0xef, 0xcd, 0xab, 0x9a, 0x78,
    };
    uint32_t status;
    bool valid;

    if (!c3_llcp_prepare_rsp_pack_source(&params, source, sizeof(source))) {
        abort();
    }
    memset(guarded_output, 0xa5, sizeof(guarded_output));
    guarded_length[0] = 0x5a5au;
    guarded_length[1] = 0xffffu;
    guarded_length[2] = 0x5a5au;
    status = r_co_util_pack(guarded_output + 2u, source, guarded_length + 1u,
                            sizeof(source), "BDDH");
    valid = status == 0u && guarded_length[1] == sizeof(expected) &&
            guarded_length[0] == 0x5a5au && guarded_length[2] == 0x5a5au &&
            guarded_output[0] == 0xa5u && guarded_output[1] == 0xa5u &&
            guarded_output[11] == 0xa5u && guarded_output[12] == 0xa5u &&
            memcmp(guarded_output + 2u, expected, sizeof(expected)) == 0;
    ESP_LOGI("c3_llcp_pack", "ROM pack status=%lu length=%u exact_bytes_and_guards=%s",
             (unsigned long)status, (unsigned)guarded_length[1], valid ? "PASS" : "FAIL");
    if (!valid) {
        abort();
    }
}
