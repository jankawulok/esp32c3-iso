/* Simplified host runtime model, not target ABI evidence. */
#pragma once
#define pdMS_TO_TICKS(ms) (ms)
int xPortInIsrContext(void);
