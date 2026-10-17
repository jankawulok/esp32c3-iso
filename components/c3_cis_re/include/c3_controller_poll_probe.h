#pragma once
/* Optional bounded controller-poll observer. One normal acquisition logger
 * drains write-once records. No command execution, offload slots or allocation. */
void c3_controller_poll_probe_drain(void);
