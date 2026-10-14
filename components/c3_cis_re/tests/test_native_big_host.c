#include "c3_native_iso_relay.h"
#include <assert.h>
static int64_t mock_time;
int64_t esp_timer_get_time(void) { return mock_time; }
static unsigned connects,disconnects;
static void receive(esp_ble_iso_chan_t *c,const esp_ble_iso_recv_info_t *i,const uint8_t *p,uint16_t n)
{ (void)c;(void)i;(void)p;(void)n; }
static void on_connect(esp_ble_iso_chan_t *c)
{ esp_ble_iso_info_t i;assert(esp_ble_iso_chan_get_info(c,&i)==ESP_OK && i.sync_receiver.latency==2832);++connects; }
static void on_disconnect(esp_ble_iso_chan_t *c,uint8_t reason)
{ esp_ble_iso_info_t i;assert(reason==0x16 && esp_ble_iso_chan_get_info(c,&i)==ESP_OK);++disconnects; }
int main(void)
{
 esp_ble_iso_chan_io_qos_t rx={.sdu=155};esp_ble_iso_chan_qos_t q={.rx=&rx};
 esp_ble_iso_chan_ops_t ops={.recv=receive,.connected=on_connect,.disconnected=on_disconnect};
 esp_ble_iso_chan_t c={.qos=&q,.ops=&ops};esp_ble_iso_chan_t *cs[]={&c};
 esp_ble_iso_big_sync_param_t p={.bis_channels=cs,.num_bis=1,.bis_bitfield=1,.mse=3,.sync_timeout=100};
 c3_biginfo_t info={.num_bis=1,.phy=1,.bn=1,.irc=3,.nse=3,.iso_interval=8,
   .sdu_interval_us=10000,.max_pdu=200,.max_sdu=200,.sub_interval_us=994};
 esp_ble_iso_big_t *big=NULL;
 assert(c3_native_iso_relay_bind(&c)==ESP_OK);
 assert(esp_ble_iso_big_sync(7,&p,&big)==ESP_ERR_NOT_FOUND && !big);
 c3_native_iso_relay_publish_sync(7);
 p.sync_timeout=101;assert(esp_ble_iso_big_sync(7,&p,&big)==ESP_ERR_NOT_SUPPORTED && !big);p.sync_timeout=100;
 assert(c3_bis_receiver_request_start() && c3_bis_receiver_begin());
 assert(esp_ble_iso_big_sync(7,&p,&big)==ESP_OK && big);
 assert(esp_ble_iso_big_sync(7,&p,&big)==ESP_ERR_INVALID_STATE);
 assert(esp_ble_iso_big_terminate(NULL)==ESP_ERR_INVALID_ARG);
 assert(esp_ble_iso_big_terminate(big)==ESP_OK && c3_bis_receiver_stop_requested());
 assert(c3_native_iso_relay_configure(&info)==ESP_OK);
 assert(c3_native_iso_relay_connected()==ESP_OK && connects==1);
 c3_native_iso_relay_disconnected(0x16);assert(disconnects==1);
 assert(esp_ble_iso_big_terminate(big)==ESP_ERR_INVALID_STATE);
 c3_native_iso_relay_unbind();assert(!c.iso);
 c3_bis_receiver_finish(true);
 assert(c3_native_iso_relay_bind(&c)==ESP_OK);
 c3_native_iso_relay_publish_sync(7);assert(esp_ble_iso_big_sync(7,&p,&big)==ESP_OK);
 assert(c3_native_iso_relay_configure(&info)==ESP_OK);
 mock_time=1000000;assert(c3_native_iso_relay_connected()==ESP_ERR_TIMEOUT && connects==1);
 c3_native_iso_relay_unbind();
}
