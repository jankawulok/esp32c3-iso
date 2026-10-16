/* Actual ISO relay/public types; simulated task services, no radio. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "freertos/task.h"
#include "c3_native_iso_relay.h"
#include "c3_native_receiver_stats.h"
static int owner,foreign,isr;
static TaskHandle_t task=&owner;
static int64_t now=1000;
TaskHandle_t xTaskGetCurrentTaskHandle(void){return task;}
int xPortInIsrContext(void){return isr;}
void vTaskDelay(TickType_t ticks){now+=1000*ticks;}
int64_t esp_timer_get_time(void){return now;}
static unsigned callbacks;
static void receive(esp_ble_iso_chan_t *ch,const esp_ble_iso_recv_info_t *info,const uint8_t *p,uint16_t n)
{
    c3_native_receiver_rx_stats_t s;
    assert(c3_native_receiver_get_rx_stats(ch,&s)==ESP_OK);
    assert(s.callback_sdus==++callbacks && s.have_info);
    assert(s.last_info.ts==info->ts && s.last_info.seq_num==info->seq_num);
    assert(info->flags & ESP_BLE_ISO_FLAGS_TS);
    assert((p && n==100) || (!p && !n));
}
static void connected(esp_ble_iso_chan_t *ch)
{
    const esp_ble_iso_chan_path_t path={.pid=ESP_BLE_ISO_DATA_PATH_HCI,
        .format=ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT};
    assert(esp_ble_iso_setup_data_path(ch,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path)==ESP_OK);
}
int main(void)
{
    esp_ble_iso_chan_io_qos_t rx={.sdu=100,.phy=ESP_BLE_ISO_PHY_2M};
    esp_ble_iso_chan_qos_t qos={.rx=&rx,.num_subevents=3};
    esp_ble_iso_chan_ops_t ops={.recv=receive,.connected=connected};
    esp_ble_iso_chan_t ch={.qos=&qos,.ops=&ops},unknown={0};
    c3_biginfo_t big={.num_bis=1,.phy=1,.bn=1,.irc=3,.nse=3,.iso_interval=8,
        .sdu_interval_us=10000,.max_pdu=100,.max_sdu=100,.sub_interval_us=1198};
    c3_native_receiver_rx_stats_t s={0},before;
    assert(!c3_native_iso_relay_owner_ready());
    assert(c3_native_iso_relay_bind(&ch)==ESP_OK);
    assert(c3_native_iso_relay_owner_ready());
    assert(c3_native_receiver_get_rx_stats(&ch,&s)==ESP_ERR_INVALID_STATE);
    assert(c3_native_iso_relay_configure_size(&big,100)==ESP_OK);
    assert(c3_native_iso_relay_connected()==ESP_OK);
    uint8_t data[100]={0};
    c3_bis_receiver_frame_t frame={.payload=data,.length=100,.valid=true,
        .event_counter=65535,.anchor_hus=100000};
    c3_native_iso_relay_frame(&frame);
    frame.event_counter=0;frame.anchor_hus+=20000;frame.valid=false;
    c3_native_iso_relay_frame(&frame);
    frame.event_counter=1;frame.anchor_hus+=20000;frame.valid=true;frame.selected_subevent=2;
    c3_native_iso_relay_frame(&frame);
    c3_native_iso_relay_frame(&frame); /* duplicate */
    frame.event_counter=0;c3_native_iso_relay_frame(&frame); /* stale */
    assert(c3_native_receiver_get_rx_stats(&ch,&s)==ESP_OK);
    assert(s.valid_sdus==2 && s.lost_sdus==1 && s.recovered_sdus==1);
    assert(s.sequence_rejections==2 && s.callback_sdus==3 && s.callback_bytes==200);
    assert(esp_ble_iso_remove_data_path(&ch,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT)==ESP_OK);
    frame.event_counter=2;frame.anchor_hus+=20000;c3_native_iso_relay_frame(&frame);
    assert(c3_native_receiver_get_rx_stats(&ch,&s)==ESP_OK);
    assert(s.valid_sdus==3 && s.callback_sdus==3);
    before=s;task=&foreign;
    assert(!c3_native_iso_relay_owner_ready());
    assert(c3_native_receiver_get_rx_stats(&ch,&s)==ESP_ERR_INVALID_STATE);
    task=&owner;isr=1;
    assert(c3_native_receiver_get_rx_stats(&ch,&s)==ESP_ERR_INVALID_STATE);
    isr=0;
    assert(c3_native_receiver_get_rx_stats(&unknown,&s)==ESP_ERR_INVALID_STATE);
    assert(c3_native_receiver_get_rx_stats(NULL,&s)==ESP_ERR_INVALID_ARG);
    assert(memcmp(&s,&before,sizeof(s))==0);
    c3_native_iso_relay_disconnected(0x16);
    assert(c3_native_receiver_get_rx_stats(&ch,&s)==ESP_OK);
    c3_native_iso_relay_unbind();
    assert(c3_native_receiver_get_rx_stats(&ch,&s)==ESP_ERR_INVALID_STATE);
    assert(c3_native_iso_relay_bind(&ch)==ESP_OK);
    assert(c3_native_iso_relay_configure_size(&big,100)==ESP_OK);
    assert(c3_native_receiver_get_rx_stats(&ch,&s)==ESP_OK);
    assert(!s.have_info && !s.valid_sdus && !s.callback_sdus && !s.sequence_rejections);
    c3_native_iso_relay_unbind();
    puts("native relay statistics/lifecycle: PASS");
}
