#pragma once
/* Placement only, not ISR/context/ownership qualification. Default OFF.
 * Data, supplied callback/service code and native state require independent
 * DRAM/IRAM/ROM validation. No route or runtime owner is installed. */
#if defined(ESP_PLATFORM) && C3_CIS_RE_SCHED_RT_PLACEMENT
#include "esp_attr.h"
#define C3_SCHED_RT IRAM_ATTR
#else
#define C3_SCHED_RT
#endif
