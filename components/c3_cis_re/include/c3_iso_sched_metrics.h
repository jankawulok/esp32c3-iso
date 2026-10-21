#pragma once
#include <stdint.h>
enum { C3_METRIC_LOAD=0,C3_METRIC_ADMIT,C3_METRIC_NATIVE,C3_METRIC_START,C3_METRIC_COUNT };
#if C3_CIS_RE_ISO_SCHED_METRICS
#include "esp_cpu.h"
static inline __attribute__((always_inline)) uint32_t c3_iso_metric_begin(void)
{
    return esp_cpu_get_cycle_count();
}
void c3_iso_metric_end(unsigned phase,uint32_t begin);
void c3_iso_metric_log(void);
#endif
