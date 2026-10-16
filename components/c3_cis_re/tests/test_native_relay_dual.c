/* Real relay/public API, simulated task services. No controller/radio execution. */
#include <assert.h>
#include <stdio.h>
#include "freertos/task.h"
#include "c3_native_iso_relay.h"
#include "c3_native_receiver_stats.h"
#include "c3_bap_rx_contract.h"
static int owner;
TaskHandle_t xTaskGetCurrentTaskHandle(void){return &owner;}
int xPortInIsrContext(void){return 0;}
void vTaskDelay(TickType_t ticks){(void)ticks;}
int64_t esp_timer_get_time(void){return 1000;}
static esp_ble_iso_chan_t channels[2];
static esp_ble_iso_big_t *big;
static unsigned received[2],connected_count,disconnected_count,started_count,stopped_count;
static esp_ble_iso_recv_info_t last[2];
static esp_ble_iso_chan_path_t path;
static unsigned index_of(esp_ble_iso_chan_t *ch)
{assert(ch==&channels[0] || ch==&channels[1]);return ch==&channels[1];}
static void connected(esp_ble_iso_chan_t *ch)
{
    ++connected_count;
    assert(esp_ble_iso_setup_data_path(ch,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path)==ESP_OK);
    esp_ble_iso_info_t info;
    assert(esp_ble_iso_chan_get_info(ch,&info)==ESP_OK);
    assert(info.sync_receiver.bis_number==index_of(ch)+1);
}
static void receive(esp_ble_iso_chan_t *ch,const esp_ble_iso_recv_info_t *info,
    const uint8_t *payload,uint16_t length)
{
    unsigned i=index_of(ch);
    assert(connected_count==2 && started_count==1 && !disconnected_count);
    assert(info && (info->flags & ESP_BLE_ISO_FLAGS_TS));
    assert((payload && length==100 && payload[0]==i+1) || (!payload && !length));
    last[i]=*info;++received[i];
    c3_native_receiver_rx_stats_t s;
    assert(c3_native_receiver_get_rx_stats(ch,&s)==ESP_OK && s.callback_sdus==received[i]);
}
static void disconnected(esp_ble_iso_chan_t *ch,uint8_t reason)
{
    assert(reason==BT_HCI_ERR_LOCALHOST_TERM_CONN && !stopped_count);
    ++disconnected_count;
    c3_native_receiver_rx_stats_t s;
    assert(c3_native_receiver_get_rx_stats(ch,&s)==ESP_OK && s.callback_sdus==received[index_of(ch)]);
    assert(esp_ble_iso_setup_data_path(ch,ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path)==ESP_ERR_INVALID_STATE);
}
static void started(esp_ble_iso_big_t *value)
{assert(value==big && connected_count==2);++started_count;}
static void stopped(esp_ble_iso_big_t *value,uint8_t reason)
{assert(value==big && reason==BT_HCI_ERR_LOCALHOST_TERM_CONN && disconnected_count==2);++stopped_count;}
int main(void)
{
    esp_ble_audio_codec_cfg_t codec={.path_id=ESP_BLE_ISO_DATA_PATH_HCI,.id=6};
    assert(c3_bap_rx_path(&codec,&path)==ESP_OK);
    c3_bap_rx_selection_t selected;
    assert(c3_bap_rx_select(6u,6u,2u,&selected)==ESP_OK);
    esp_ble_iso_chan_io_qos_t rx={.sdu=100,.phy=ESP_BLE_ISO_PHY_2M};
    esp_ble_iso_chan_qos_t qos={.rx=&rx,.num_subevents=3};
    esp_ble_iso_chan_ops_t ops={.recv=receive,.connected=connected,.disconnected=disconnected};
    for(unsigned i=0;i<2;i++)channels[i]=(esp_ble_iso_chan_t){.qos=&qos,.ops=&ops};
    esp_ble_iso_big_cb_t cb={.started=started,.stopped=stopped};
    assert(esp_ble_iso_big_register_cb(&cb)==ESP_OK);
    assert(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
    assert(c3_native_iso_relay_bind(NULL)==ESP_OK);
    c3_native_iso_relay_publish_sync(1);
    esp_ble_iso_chan_t *list[]={&channels[0],&channels[1]};
    esp_ble_iso_big_sync_param_t request={.bis_channels=list,.num_bis=selected.count,.bis_bitfield=selected.iso_mask,.mse=3,.sync_timeout=100};
    assert(esp_ble_iso_big_sync(1,&request,&big)==ESP_OK && big);
    assert(c3_native_iso_relay_channel_count()==2);
    c3_biginfo_t info={.num_bis=2,.phy=1,.bn=1,.irc=3,.nse=3,.iso_interval=8,
        .sdu_interval_us=10000,.max_pdu=100,.max_sdu=100,.sub_interval_us=1198,.bis_spacing_us=3594};
    assert(c3_native_iso_relay_configure_size(&info,100)==ESP_OK);
    c3_bis_receiver_receiving();
    uint8_t payload[2][100]={{1},{2}};
    /* Shared BIG anchor, including controller wrap. BIS2 arrives first. */
    c3_bis_receiver_frame_t f={.payload=payload[1],.length=100,.valid=true,.event_counter=65535,
        .anchor_hus=C3_BIS_SDU_CLOCK_WRAP-10000};
    c3_native_iso_relay_frame_bis(2,&f);
    f.payload=payload[0];c3_native_iso_relay_frame_bis(1,&f);
    assert(last[0].ts==last[1].ts && last[0].seq_num==0 && last[1].seq_num==0);
    uint32_t initial_ts=last[0].ts;
    f.anchor_hus=10000;f.event_counter=0;f.payload=NULL;f.length=0;f.valid=false;
    c3_native_iso_relay_frame_bis(1,&f);
    f.payload=payload[1];f.length=100;f.valid=true;f.selected_subevent=2;
    c3_native_iso_relay_frame_bis(2,&f);
    assert(last[0].ts==last[1].ts && (uint32_t)(last[0].ts-initial_ts)==10000);
    assert(last[0].seq_num==1 && last[1].seq_num==1);
    assert((last[0].flags & ~ESP_BLE_ISO_FLAGS_TS)==ESP_BLE_ISO_FLAGS_LOST);
    c3_native_iso_relay_frame_bis(2,&f); /* Duplicate only on BIS2. */
    f.event_counter=65535;c3_native_iso_relay_frame_bis(2,&f); /* Stale only on BIS2. */
    assert(esp_ble_iso_remove_data_path(&channels[1],ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT)==ESP_OK);
    f.event_counter=1;f.anchor_hus=30000;
    c3_native_iso_relay_frame_bis(2,&f);
    f.payload=payload[0];f.selected_subevent=0;c3_native_iso_relay_frame_bis(1,&f);
    assert(received[0]==3 && received[1]==2 && last[0].seq_num==2);
    assert(esp_ble_iso_setup_data_path(&channels[1],ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path)==ESP_OK);
    f.event_counter=2;f.anchor_hus=50000;f.payload=payload[1];c3_native_iso_relay_frame_bis(2,&f);
    f.payload=payload[0];c3_native_iso_relay_frame_bis(1,&f);
    assert(last[0].seq_num==3 && last[1].seq_num==3 && last[0].ts==last[1].ts);
    c3_native_receiver_rx_stats_t s[2];
    for(unsigned i=0;i<2;i++)assert(c3_native_receiver_get_rx_stats(&channels[i],&s[i])==ESP_OK);
    assert(s[0].valid_sdus==3 && s[0].lost_sdus==1 && !s[0].sequence_rejections);
    assert(s[1].valid_sdus==4 && !s[1].lost_sdus && s[1].sequence_rejections==2 && s[1].recovered_sdus==2);
    assert(s[0].callback_bytes==300 && s[1].callback_bytes==300);
    /* Removing BIS1 must likewise leave BIS2 delivering; reinstall does not
     * reset either channel's sequence or the shared clock. */
    assert(esp_ble_iso_remove_data_path(&channels[0],ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT)==ESP_OK);
    f.event_counter=3;f.anchor_hus=70000;f.payload=payload[0];
    c3_native_iso_relay_frame_bis(1,&f);
    f.payload=payload[1];c3_native_iso_relay_frame_bis(2,&f);
    assert(received[0]==4 && received[1]==4 && last[1].seq_num==4);
    assert(esp_ble_iso_setup_data_path(&channels[0],ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT,&path)==ESP_OK);
    f.event_counter=4;f.anchor_hus=90000;f.payload=payload[0];
    c3_native_iso_relay_frame_bis(1,&f);
    f.payload=payload[1];c3_native_iso_relay_frame_bis(2,&f);
    assert(received[0]==5 && received[1]==5 && last[0].seq_num==5 && last[1].seq_num==5);
    assert(last[0].ts==last[1].ts);
    assert(esp_ble_iso_big_terminate(big)==ESP_OK);
    assert(c3_bis_receiver_stop_requested() && !disconnected_count && !stopped_count);
    assert(esp_ble_iso_big_terminate(big)==ESP_ERR_INVALID_STATE);
    /* Backend cleanup completion, not terminate request, authorizes callbacks. */
    c3_native_iso_relay_disconnected(0);
    c3_native_iso_relay_disconnected(0);
    assert(disconnected_count==2 && stopped_count==1 && started_count==1);
    unsigned total=received[0]+received[1];
    c3_native_iso_relay_frame_bis(1,&f);c3_native_iso_relay_frame_bis(2,&f);
    assert(received[0]+received[1]==total);
    c3_native_iso_relay_unbind();
    assert(c3_native_receiver_get_rx_stats(&channels[1],&s[1])==ESP_ERR_INVALID_STATE);
    c3_bis_receiver_finish(true);
    puts("native dual relay timestamp/sequence/path/termination: PASS");
}
