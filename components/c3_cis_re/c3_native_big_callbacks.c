#include "c3_native_big_callbacks.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#define LISTENERS 4u
static esp_ble_iso_big_cb_t *listeners[LISTENERS];
static unsigned count;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
esp_err_t esp_ble_iso_big_register_cb(esp_ble_iso_big_cb_t *cb)
{
    if(!cb) return ESP_ERR_INVALID_ARG;
    if(xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    portENTER_CRITICAL(&lock);
    for(unsigned i=0;i<count;++i) if(listeners[i]==cb) {
        portEXIT_CRITICAL(&lock);return ESP_FAIL; /* Stock public duplicate error. */
    }
    if(count==LISTENERS) { portEXIT_CRITICAL(&lock);return ESP_ERR_NO_MEM; }
    listeners[count++]=cb;
    portEXIT_CRITICAL(&lock);
    return ESP_OK;
}
static unsigned snapshot(esp_ble_iso_big_cb_t out[LISTENERS])
{
    portENTER_CRITICAL(&lock);
    unsigned n=count;
    for(unsigned i=0;i<n;++i) out[i]=*listeners[i];
    portEXIT_CRITICAL(&lock);
    return n;
}
void c3_native_big_notify_started(esp_ble_iso_big_t *big)
{
    esp_ble_iso_big_cb_t copy[LISTENERS];
    unsigned n=snapshot(copy);
    for(unsigned i=0;i<n;++i) if(copy[i].started) copy[i].started(big);
}
void c3_native_big_notify_stopped(esp_ble_iso_big_t *big,uint8_t reason)
{
    esp_ble_iso_big_cb_t copy[LISTENERS];
    unsigned n=snapshot(copy);
    for(unsigned i=0;i<n;++i) if(copy[i].stopped) copy[i].stopped(big,reason);
}
