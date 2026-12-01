#pragma once
#include "c3_native_iso_contract.h"
/* Owner-task backend notifications. Registered public callback objects must
 * remain address-stable/alive and immutable for process lifetime (no native
 * unregister API). Four listeners; callbacks run outside the registry lock. */
void c3_native_big_notify_started(esp_ble_iso_big_t *big);
void c3_native_big_notify_stopped(esp_ble_iso_big_t *big,uint8_t reason);
