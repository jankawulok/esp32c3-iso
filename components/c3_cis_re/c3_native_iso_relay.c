#include "c3_native_iso_relay.h"
#include "c3_native_iso_cis.h"
#include "c3_native_iso_cig.h"
#include "c3_native_iso_broadcaster.h"
#include "c3_native_receiver_stats.h"
#include "c3_native_big_callbacks.h"
#include "c3_bis_sequence.h"
#include <../host/iso_internal.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdatomic.h>
static _Atomic(TaskHandle_t) owner_task;
static bool is_owner(void)
{
    if (xPortInIsrContext()) return false;
    TaskHandle_t owner=atomic_load_explicit(&owner_task,memory_order_acquire);
    return owner && owner==xTaskGetCurrentTaskHandle();
}
bool c3_native_iso_relay_owner_ready(void) { return is_owner(); }
static esp_ble_iso_chan_t *bound_channel;
static esp_ble_iso_chan_t *second_channel;
static struct bt_conn second_connection;
static c3_bis_sdu_sequence_t second_sequence;
static bool second_path;
static esp_ble_iso_info_t second_info;
static const esp_ble_iso_chan_t *second_info_channel;
static bool requested_second_path;
static c3_bis_sdu_sequence_t sdu_sequence;
static struct bt_conn connection;
static bool configured,connected,output_path;
static uint16_t configured_sdu;
static c3_native_receiver_rx_stats_t rx_stats[2];
static void observe_sdu(unsigned index,const c3_bis_receiver_frame_t *frame)
{
    c3_native_receiver_rx_stats_t *s=&rx_stats[index];
    if(frame->valid){++s->valid_sdus;if(frame->selected_subevent>0u)++s->recovered_sdus;}
    else ++s->lost_sdus;
}
static void observe_callback(unsigned index,const esp_ble_iso_recv_info_t *info,uint16_t bytes)
{
    c3_native_receiver_rx_stats_t *s=&rx_stats[index];
    ++s->callback_sdus;s->callback_bytes+=bytes;s->last_info=*info;s->have_info=true;
}

static c3_bis_timing_t timestamp_timing;
static c3_bis_timestamp_clock_t timestamp_clock;
static uint32_t timestamp_bis_offset_us;
/* All native jobs carry the selected BIS first anchor, excluding copy offsets.
 * Dual jobs carry BIS1/BIG anchor for both channels. Normalize single BIS2. */
static bool frame_timestamp(const c3_bis_receiver_frame_t *frame,uint32_t *out)
{
    if (!configured || frame->anchor_hus>=C3_BIS_SDU_CLOCK_WRAP) return false;
    uint64_t anchor=(frame->anchor_hus+C3_BIS_SDU_CLOCK_WRAP-
        2u*(uint64_t)timestamp_bis_offset_us)%C3_BIS_SDU_CLOCK_WRAP;
    return c3_bis_timestamp_next(&timestamp_clock,&timestamp_timing,anchor,out);
}
static bool lifecycle_callback;
static struct bt_iso_big owned_big;
static bool sync_published,big_pending,big_active;
static uint16_t published_sync;
static int64_t sync_deadline_us, last_valid_us;
static uint32_t session_timeout_ms;
static uint8_t completion_reason;
static portMUX_TYPE info_lock=portMUX_INITIALIZER_UNLOCKED;
static const esp_ble_iso_chan_t *info_channel;
static esp_ble_iso_info_t published_info;
static bool info_valid, path_usable, published_path;
enum { PATH_IDLE, PATH_PENDING, PATH_DONE };
static unsigned path_mailbox;
static bool requested_path;
static esp_err_t path_result;
/* Fixed BIG-sync request; no caller parameter, channel-array or out pointer. */
enum { SYNC_IDLE, SYNC_PENDING, SYNC_DONE };
static atomic_uint sync_mailbox;
static bool sync_available;
static const esp_ble_iso_chan_t *sync_channel;
static uint16_t sync_handle_snapshot, requested_sync_handle, requested_sync_timeout;
static uint8_t selected_bis=1u, requested_bis=1u;
static uint32_t sync_generation, requested_sync_generation;
static esp_err_t sync_result;
static void publish_sync_state(void)
{
    portENTER_CRITICAL(&info_lock);
    ++sync_generation;
    sync_available=sync_published && !big_pending && !big_active && !connected;
    sync_channel=sync_available ? bound_channel : NULL;
    sync_handle_snapshot=published_sync;
    if (sync_mailbox==SYNC_PENDING) {
        sync_result=ESP_ERR_INVALID_STATE;sync_mailbox=SYNC_DONE;
    }
    portEXIT_CRITICAL(&info_lock);
}
static void update_path_publication(void)
{
    portENTER_CRITICAL(&info_lock);
    path_usable=connected && !completion_reason;
    published_path=output_path;
    if (!path_usable && path_mailbox==PATH_PENDING) {
        path_result=ESP_ERR_INVALID_STATE;path_mailbox=PATH_DONE;
    }
    portEXIT_CRITICAL(&info_lock);
}
static esp_err_t path_request(const esp_ble_iso_chan_t *chan,bool enable)
{
    portENTER_CRITICAL(&info_lock);
    bool second=chan==second_info_channel && second_info_channel;
    bool accepted=info_valid && (chan==info_channel || second) && path_usable &&
        path_mailbox==PATH_IDLE && (second?second_path:published_path)!=enable;
    if (accepted) { requested_path=enable;requested_second_path=second;path_mailbox=PATH_PENDING; }
    portEXIT_CRITICAL(&info_lock);
    if (!accepted) return ESP_ERR_INVALID_STATE;
    int64_t deadline=esp_timer_get_time()+100000;
    for (;;) {
        int64_t now=esp_timer_get_time();
        portENTER_CRITICAL(&info_lock);
        if (path_mailbox==PATH_DONE) {
            esp_err_t result=path_result;path_mailbox=PATH_IDLE;
            portEXIT_CRITICAL(&info_lock);return result;
        }
        if (now>=deadline) {
            /* Same lock as owner application: cancel an unapplied request. */
            path_mailbox=PATH_IDLE;
            portEXIT_CRITICAL(&info_lock);return ESP_ERR_TIMEOUT;
        }
        portEXIT_CRITICAL(&info_lock);
        vTaskDelay(1);
    }
}
static void publish_info(bool valid)
{
    portENTER_CRITICAL(&info_lock);
    info_valid=valid;
    path_usable=valid && connected && !completion_reason;
    published_path=output_path;
    if (!path_usable && path_mailbox==PATH_PENDING) {
        path_result=ESP_ERR_INVALID_STATE;path_mailbox=PATH_DONE;
    }
    info_channel=valid ? bound_channel : NULL;
    if (valid) published_info=connection.iso.info;
    second_info_channel=valid?second_channel:NULL;
    if(valid && second_channel)second_info=second_connection.iso.info;
    portEXIT_CRITICAL(&info_lock);
}
/* Single fixed command slot. OPEN publishes the owned BIG capability; QUEUED
 * transfers one application request to the owner. No object pointer is queued. */
enum { TERMINATE_CLOSED, TERMINATE_OPEN, TERMINATE_QUEUED };
static atomic_uint terminate_mailbox;


esp_err_t c3_native_iso_relay_bind(esp_ble_iso_chan_t *channel)
{
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    TaskHandle_t expected=NULL;
    if (!atomic_compare_exchange_strong(&owner_task,&expected,xTaskGetCurrentTaskHandle()))
        return ESP_ERR_INVALID_STATE;
    if (channel && channel->iso) { atomic_store(&owner_task,NULL);return ESP_ERR_INVALID_STATE; }
    esp_ble_iso_chan_t *channels[]={channel};
    esp_ble_iso_big_sync_param_t p={.bis_channels=channels,.num_bis=1,
        .bis_bitfield=ESP_BLE_ISO_BIS_INDEX_BIT(1),.sync_timeout=100,.mse=3};
    esp_err_t rc=channel ? c3_native_iso_validate_big_sync(&p) : ESP_OK;
    if (rc!=ESP_OK) { atomic_store(&owner_task,NULL);return rc; }
    rx_stats[0]=(c3_native_receiver_rx_stats_t){0};rx_stats[1]=(c3_native_receiver_rx_stats_t){0};
    sdu_sequence=(c3_bis_sdu_sequence_t){0};configured=connected=output_path=false;
    timestamp_clock=(c3_bis_timestamp_clock_t){0};
    sync_published=big_pending=big_active=false;completion_reason=0;
    session_timeout_ms=C3_CIS_RE_RX_SILENCE_MS;
    configured_sdu=0;
    bound_channel=channel;second_channel=NULL;second_path=false;second_sequence=(c3_bis_sdu_sequence_t){0};selected_bis=1u;
    return ESP_OK;
}
bool c3_native_iso_relay_prepare_ready(void)
{
    return is_owner() && bound_channel && big_pending && !connected && !configured &&
        bound_channel->state==BT_ISO_STATE_DISCONNECTED;
}
uint8_t c3_native_iso_relay_bis_index(void)
{ return is_owner() ? selected_bis : 0u; }
bool c3_native_iso_relay_start_ready(void)
{
    return is_owner() && bound_channel && big_pending && configured && !connected &&
        bound_channel->state==BT_ISO_STATE_DISCONNECTED;
}
esp_ble_iso_chan_t *c3_native_iso_relay_channel(void)
{
    return is_owner() ? bound_channel : NULL;
}
void c3_native_iso_relay_unbind(void)
{
    if (!is_owner()) return;
    atomic_store_explicit(&terminate_mailbox,TERMINATE_CLOSED,memory_order_release);
    publish_info(false);
    if (bound_channel && bound_channel->iso==&connection) bound_channel->iso=NULL;
    if(second_channel && second_channel->iso==&second_connection)second_channel->iso=NULL;
    second_channel=NULL;second_path=false;second_sequence=(c3_bis_sdu_sequence_t){0};
    bound_channel=NULL;sdu_sequence=(c3_bis_sdu_sequence_t){0};
    configured=connected=output_path=false;
    timestamp_clock=(c3_bis_timestamp_clock_t){0};
    sync_published=big_pending=big_active=false;completion_reason=0;
    publish_sync_state();
    atomic_store_explicit(&owner_task,NULL,memory_order_release);
}
void c3_native_iso_relay_frame(const c3_bis_receiver_frame_t *frame)
{
    if (!is_owner() || !frame || !bound_channel ||
        (frame->valid && (!frame->payload || !frame->length ||
                         frame->length>C3_BIS_SDU_BYTES || (configured_sdu && frame->length>configured_sdu)))) return;
    /* Radio start acknowledgment alone does not establish a BIG sync.
     * Publish connection only after the first validated encoded BIS frame. */
    if (!connected && big_pending && frame->valid) {
        if (c3_native_iso_relay_connected()!=ESP_OK) return;
    }
    if (!connected) return;
    uint16_t sequence;
    if (!c3_bis_sdu_sequence_next(&sdu_sequence,frame->event_counter,&sequence)) {
        ++rx_stats[0].sequence_rejections;return;
    }
    observe_sdu(0,frame);
    if (frame->valid) last_valid_us=esp_timer_get_time();
    if (!output_path) return;
    uint32_t timestamp=0;
    bool timestamp_valid=frame_timestamp(frame,&timestamp);
    const esp_ble_iso_recv_info_t info={
        .ts=timestamp,.seq_num=sequence,
        .flags=(frame->valid ? BT_ISO_FLAGS_VALID : BT_ISO_FLAGS_LOST) |
               (timestamp_valid ? ESP_BLE_ISO_FLAGS_TS : 0u),
    };
    observe_callback(0,&info,frame->valid?frame->length:0u);
    bound_channel->ops->recv(bound_channel,&info,frame->valid ? frame->payload : NULL,
        frame->valid ? frame->length : 0u);
}

esp_err_t c3_native_iso_relay_check_transport_size(const c3_biginfo_t *info,uint16_t required)
{
    if (!is_owner() || !bound_channel || connected) return ESP_ERR_INVALID_STATE;
    if (!info) return ESP_ERR_INVALID_ARG;
    if(selected_bis>info->num_bis)return ESP_ERR_NOT_SUPPORTED;
    /* Borrowed public objects must still describe an admitted RX channel. */
    esp_ble_iso_chan_t *channels[]={bound_channel};
    const esp_ble_iso_big_sync_param_t request={.bis_channels=channels,.num_bis=1,
        .bis_bitfield=ESP_BLE_ISO_BIS_INDEX_BIT(1),.mse=3,.sync_timeout=100};
    esp_err_t shape=c3_native_iso_validate_big_sync(&request);
    if (shape!=ESP_OK) return shape;
    if (!required || required>C3_BIS_SDU_BYTES || required>info->max_sdu || required>info->max_pdu) return ESP_ERR_NOT_SUPPORTED;
    c3_bis_timing_t timing;
    if (!c3_bis_timing_build(info,0,&timing) || info->nse!=3) return ESP_ERR_NOT_SUPPORTED;
    /* Application capacities must cover the discovered transport. Zero is
     * unspecified, as in the request validator. Reject before publishing any
     * connection state; never truncate a valid SDU to fit application QoS. */
    if(second_channel) {
        esp_ble_iso_chan_t *both[]={bound_channel,second_channel};
        esp_ble_iso_big_sync_param_t dual={.bis_channels=both,.num_bis=2,.bis_bitfield=3,.mse=3,.sync_timeout=100};
        if(c3_native_iso_validate_big_sync(&dual)!=ESP_OK || info->num_bis!=2 || !required || required>C3_BIS_SDU_BYTES)return ESP_ERR_NOT_SUPPORTED;
        const esp_ble_iso_chan_io_qos_t *other=second_channel->qos->rx;
        if((other->sdu && other->sdu<required)||(other->max_pdu && other->max_pdu<required))return ESP_ERR_NOT_SUPPORTED;
    }
    const esp_ble_iso_chan_io_qos_t *rx=bound_channel->qos->rx;
    if ((rx->sdu && rx->sdu<required) ||
        (rx->max_pdu && rx->max_pdu<required))
        return ESP_ERR_NOT_SUPPORTED;
    return ESP_OK;
}
esp_err_t c3_native_iso_relay_check_transport(const c3_biginfo_t *info)
{ return c3_native_iso_relay_check_transport_size(info,info ? info->max_sdu : 0); }
esp_err_t c3_native_iso_relay_configure_size(const c3_biginfo_t *info,uint16_t required)
{
    esp_err_t rc=c3_native_iso_relay_check_transport_size(info,required);
    if (rc!=ESP_OK) return rc;
    c3_bis_timing_t timing;
    if (!c3_bis_timing_build(info,0,&timing)) return ESP_ERR_NOT_SUPPORTED;
    /* Local backend BIG identity0/BIS1, not a controller-issued ISO handle.
     * Unframed BN1/PTO0 ISO interval==SDU interval: transport latency equals
     * BIG sync delay (same formula in NimBLE ble_ll_iso_big.c). */
    const struct bt_conn next={.handle=0xffff,.type=BT_CONN_TYPE_ISO,
        .state=BT_CONN_CONNECTED,.iso={.chan=bound_channel,.info={
            .type=BT_ISO_CHAN_TYPE_SYNC_RECEIVER,.iso_interval=info->iso_interval,
            .max_subevent=info->nse,.can_send=false,.can_recv=true,
            .sync_receiver={.big_handle=0,.bis_number=selected_bis,.latency=timing.big_sync_delay_us,
                .pto=0,.max_pdu=info->max_pdu,.bn=info->bn,.irc=info->irc}}}};
    connection=next;
    if(second_channel){second_connection=next;second_connection.iso.chan=second_channel;second_connection.iso.info.sync_receiver.bis_number=2u;}
    timestamp_timing=timing;
    timestamp_bis_offset_us=second_channel ? 0u : (selected_bis-1u)*info->bis_spacing_us;
    timestamp_clock=(c3_bis_timestamp_clock_t){0};
    configured_sdu=required;
    configured=true;
    return ESP_OK;
}
esp_err_t c3_native_iso_relay_connected(void)
{
    if (!is_owner() || !bound_channel || !configured || connected) return ESP_ERR_INVALID_STATE;
    if (c3_native_iso_relay_poll(esp_timer_get_time())==ESP_ERR_TIMEOUT) return ESP_ERR_TIMEOUT;
    if (big_pending && c3_bis_receiver_stop_requested()) return ESP_ERR_INVALID_STATE;
    bound_channel->iso=&connection;
    bound_channel->state=BT_ISO_STATE_CONNECTED;
    connected=true;
    if(second_channel){second_channel->iso=&second_connection;second_channel->state=BT_ISO_STATE_CONNECTED;}
    publish_info(true);
    bool notify_big=big_pending;
    if (big_pending) { big_pending=false;big_active=true; }
    lifecycle_callback=true;
    if (bound_channel->ops->connected) bound_channel->ops->connected(bound_channel);
    if(second_channel && second_channel->ops->connected)second_channel->ops->connected(second_channel);
    if (notify_big) c3_native_big_notify_started(&owned_big);
    lifecycle_callback=false;
    return ESP_OK;
}
void c3_native_iso_relay_disconnected(uint8_t reason)
{
    if (!is_owner() || !bound_channel || (!connected && !big_pending)) return;
    bool notify_big=big_pending || big_active;
    /* A cancelled accepted request also completes exactly once. Publish the
     * prepared info during its callback when transport configuration exists. */
    atomic_store_explicit(&terminate_mailbox,TERMINATE_CLOSED,memory_order_release);
    /* Close delivery and command admission before invoking application code.
     * Keep configured info queryable during the completion callback. */
    connected=output_path=second_path=false;big_active=big_pending=false;sync_published=false;
    update_path_publication();
    publish_sync_state();
    if (configured) { bound_channel->iso=&connection;publish_info(true); }
    bound_channel->state=BT_ISO_STATE_DISCONNECTED;
    connection.state=BT_CONN_DISCONNECT_COMPLETE;
    uint8_t stopped_reason=completion_reason ? completion_reason : reason;
    lifecycle_callback=true;
    if (bound_channel->ops->disconnected) bound_channel->ops->disconnected(bound_channel,stopped_reason);
    if(second_channel){second_channel->state=BT_ISO_STATE_DISCONNECTED;second_connection.state=BT_CONN_DISCONNECT_COMPLETE;
        if(second_channel->ops->disconnected)second_channel->ops->disconnected(second_channel,stopped_reason);}
    /* Stock clears BIG contents before stopped; keep channel info queryable
     * under the existing local receiver contract until explicit detach. */
    owned_big=(struct bt_iso_big){0};
    if (notify_big) c3_native_big_notify_stopped(&owned_big,stopped_reason);
    lifecycle_callback=false;
    /* Info remains queryable until owner explicitly unbinds after callback. */
}
/* Native symbol subset: no host pool lookup or undocumented controller state.
 * Reject other channels rather than claiming ownership of stock host objects. */
esp_err_t esp_ble_iso_chan_get_info(esp_ble_iso_chan_t *chan,esp_ble_iso_info_t *out)
{
    if (!chan || !out) return ESP_ERR_INVALID_ARG;
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    if (c3_native_iso_cis_owns(chan)) return c3_native_iso_cis_get_info(chan,out);
    if (c3_native_iso_cig_owns(chan)) return c3_native_iso_cig_get_info(chan,out);
    if (c3_native_iso_broadcaster_owns_chan(chan)) return c3_native_iso_broadcaster_get_info(chan,out);
    portENTER_CRITICAL(&info_lock);
    bool available=info_valid && (chan==info_channel || chan==second_info_channel);
    if (available) *out=chan==second_info_channel?second_info:published_info;
    portEXIT_CRITICAL(&info_lock);
    return available ? ESP_OK : ESP_ERR_INVALID_STATE;
}

void c3_native_iso_relay_publish_sync(uint16_t handle)
{
    if (is_owner() && !connected && !big_pending && !big_active) {
        published_sync=handle;
        sync_published=true;
        publish_sync_state();
    }
}
/* Called only by the owner while holding info_lock. No application callbacks. */
static esp_err_t accept_sync(uint16_t handle,uint16_t timeout,uint8_t index)
{
    if (!sync_published || handle!=published_sync) return ESP_ERR_NOT_FOUND;
    if (big_pending || big_active || connected) return ESP_ERR_INVALID_STATE;
    selected_bis=index;
    owned_big=(struct bt_iso_big){.num_bis=1,.handle=0};
    sys_slist_init(&owned_big.bis_channels);
    sys_slist_append(&owned_big.bis_channels,&bound_channel->node);
    session_timeout_ms=(uint32_t)timeout*10u;
    sync_deadline_us=esp_timer_get_time()+(int64_t)session_timeout_ms*1000;
    completion_reason=0;sdu_sequence=(c3_bis_sdu_sequence_t){0};output_path=false;last_valid_us=0;
    big_pending=true;sync_available=false;sync_channel=NULL;
    atomic_store_explicit(&terminate_mailbox,TERMINATE_OPEN,memory_order_release);
    return ESP_OK;
}
esp_err_t esp_ble_iso_big_sync(uint16_t handle,esp_ble_iso_big_sync_param_t *param,
                               esp_ble_iso_big_t **out_big)
{
    if (!out_big) return ESP_ERR_INVALID_ARG;
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    esp_err_t rc=c3_native_iso_validate_big_sync(param);
    if (rc!=ESP_OK) return rc;
    if(param->num_bis==2u) {
        if(!is_owner())return ESP_ERR_NOT_SUPPORTED; /* Foreign multi-channel binding is not admitted. */
        portENTER_CRITICAL(&info_lock);
        if(bound_channel || sync_mailbox!=SYNC_IDLE || big_pending || big_active || connected)rc=ESP_ERR_INVALID_STATE;
        else if(param->bis_channels[0]->iso || param->bis_channels[1]->iso ||
            param->bis_channels[0]->state!=BT_ISO_STATE_DISCONNECTED || param->bis_channels[1]->state!=BT_ISO_STATE_DISCONNECTED)rc=ESP_ERR_INVALID_STATE;
        else {
            bound_channel=param->bis_channels[0];second_channel=param->bis_channels[1];
            rc=accept_sync(handle,param->sync_timeout,1u);
            if(rc==ESP_OK){owned_big.num_bis=2u;sys_slist_append(&owned_big.bis_channels,&second_channel->node);
                second_sequence=(c3_bis_sdu_sequence_t){0};second_path=false;}
            else bound_channel=second_channel=NULL;
        }
        portEXIT_CRITICAL(&info_lock);
        if(rc==ESP_OK)*out_big=&owned_big;
        return rc;
    }
    portENTER_CRITICAL(&info_lock);
    if (is_owner()) {
        if(sync_mailbox!=SYNC_IDLE || (bound_channel && param->bis_channels[0]!=bound_channel)) {
            rc=ESP_ERR_INVALID_STATE;
        } else if(!bound_channel) {
            /* Owner request supplies stable application storage only after PA
             * publication. Reject before binding; rollback any failed accept. */
            esp_ble_iso_chan_t *channel=param->bis_channels[0];
            if(channel->iso || channel->state!=BT_ISO_STATE_DISCONNECTED)
                rc=ESP_ERR_INVALID_STATE;
            else if(!sync_published || handle!=published_sync) rc=ESP_ERR_NOT_FOUND;
            else if(big_pending || big_active || connected) rc=ESP_ERR_INVALID_STATE;
            else {
                bound_channel=channel;
                rc=accept_sync(handle,param->sync_timeout,param->bis_bitfield==ESP_BLE_ISO_BIS_INDEX_BIT(2)?2u:1u);
                if(rc!=ESP_OK) bound_channel=NULL;
            }
        } else rc=accept_sync(handle,param->sync_timeout,param->bis_bitfield==ESP_BLE_ISO_BIS_INDEX_BIT(2)?2u:1u);
        portEXIT_CRITICAL(&info_lock);
        if (rc==ESP_OK) *out_big=&owned_big;
        return rc;
    }
    rc=!sync_available || sync_mailbox!=SYNC_IDLE || param->bis_channels[0]!=sync_channel ?
        ESP_ERR_INVALID_STATE : handle!=sync_handle_snapshot ? ESP_ERR_NOT_FOUND : ESP_OK;
    if (rc==ESP_OK) {
        requested_bis=param->bis_bitfield==ESP_BLE_ISO_BIS_INDEX_BIT(2)?2u:1u;
        requested_sync_handle=handle;requested_sync_timeout=param->sync_timeout;
        requested_sync_generation=sync_generation;sync_mailbox=SYNC_PENDING;
    }
    portEXIT_CRITICAL(&info_lock);
    if (rc!=ESP_OK) return rc;
    int64_t deadline=esp_timer_get_time()+100000;
    for (;;) {
        int64_t now=esp_timer_get_time();
        portENTER_CRITICAL(&info_lock);
        if (sync_mailbox==SYNC_DONE) {
            rc=sync_result;sync_mailbox=SYNC_IDLE;
            portEXIT_CRITICAL(&info_lock);
            if (rc==ESP_OK) *out_big=&owned_big;
            return rc;
        }
        if (now>=deadline) {
            sync_mailbox=SYNC_IDLE;
            portEXIT_CRITICAL(&info_lock);return ESP_ERR_TIMEOUT;
        }
        portEXIT_CRITICAL(&info_lock);vTaskDelay(1);
    }
}
esp_err_t esp_ble_iso_big_terminate(esp_ble_iso_big_t *big)
{
    if (!big) return ESP_ERR_INVALID_ARG;
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle())
        return ESP_ERR_INVALID_STATE;
    if (c3_native_iso_broadcaster_owns_big(big))
        return c3_native_iso_broadcaster_terminate(big);
    if (big!=&owned_big)
        return ESP_ERR_INVALID_STATE;
    if (!is_owner()) {
        unsigned expected=TERMINATE_OPEN;
        return atomic_compare_exchange_strong_explicit(&terminate_mailbox,&expected,
            TERMINATE_QUEUED,memory_order_acq_rel,memory_order_acquire)
            ? ESP_OK : ESP_ERR_INVALID_STATE; /* Accepted, not yet stopped. */
    }
    if (lifecycle_callback || (!big_pending && !big_active) || completion_reason) return ESP_ERR_INVALID_STATE;
    if (!c3_bis_receiver_request_stop()) return ESP_ERR_INVALID_STATE;
    atomic_store_explicit(&terminate_mailbox,TERMINATE_CLOSED,memory_order_release);
    completion_reason=BT_HCI_ERR_LOCALHOST_TERM_CONN;
    update_path_publication();
    return ESP_OK;
}

/* Transparent controller-to-host path uses the fixed encoded frame dispatcher.
 * No HCI ISO handle or stock host pool is fabricated by this local backend. */
esp_err_t esp_ble_iso_setup_data_path(const esp_ble_iso_chan_t *chan,uint8_t dir,
                                     const esp_ble_iso_chan_path_t *path)
{
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    if (!chan || !path || (dir!=ESP_BLE_ISO_DATA_PATH_DIR_INPUT &&
        dir!=ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT)) return ESP_ERR_INVALID_ARG;
    if (c3_native_iso_cis_owns(chan)) return c3_native_iso_cis_setup_data_path(chan,dir,path);
    if (c3_native_iso_cig_owns(chan)) return c3_native_iso_cig_setup_data_path(chan,dir,path);
    if (c3_native_iso_broadcaster_owns_chan(chan)) return c3_native_iso_broadcaster_setup_data_path(chan,dir,path);
    if (dir!=ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT || path->pid!=ESP_BLE_ISO_DATA_PATH_HCI ||
        path->format!=ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT || path->cid || path->vid ||
        path->delay || path->cc_len) return ESP_ERR_NOT_SUPPORTED;
    if (!is_owner()) return path_request(chan,true);
    portENTER_CRITICAL(&info_lock);
    bool second=chan==second_channel && second_channel;
    bool available=path_mailbox==PATH_IDLE && (chan==bound_channel || second) && connected &&
        !completion_reason && !(second?second_path:output_path);
    if (available) {if(second)second_path=true;else output_path=published_path=true;}
    portEXIT_CRITICAL(&info_lock);
    return available ? ESP_OK : ESP_ERR_INVALID_STATE;
}
esp_err_t esp_ble_iso_remove_data_path(const esp_ble_iso_chan_t *chan,uint8_t dir)
{
    if (xPortInIsrContext() || !xTaskGetCurrentTaskHandle()) return ESP_ERR_INVALID_STATE;
    if (!chan || (dir!=ESP_BLE_ISO_DATA_PATH_DIR_INPUT &&
        dir!=ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT)) return ESP_ERR_INVALID_ARG;
    if (c3_native_iso_cis_owns(chan)) return c3_native_iso_cis_remove_data_path(chan,dir);
    if (c3_native_iso_cig_owns(chan)) return c3_native_iso_cig_remove_data_path(chan,dir);
    if (c3_native_iso_broadcaster_owns_chan(chan)) return c3_native_iso_broadcaster_remove_data_path(chan,dir);
    if (dir!=ESP_BLE_ISO_DATA_PATH_DIR_OUTPUT) return ESP_ERR_NOT_SUPPORTED;
    if (!is_owner()) return path_request(chan,false);
    portENTER_CRITICAL(&info_lock);
    bool second=chan==second_channel && second_channel;
    bool available=path_mailbox==PATH_IDLE && (chan==bound_channel || second) && connected &&
        !completion_reason && (second?second_path:output_path);
    if (available) {if(second)second_path=false;else output_path=published_path=false;}
    portEXIT_CRITICAL(&info_lock);
    return available ? ESP_OK : ESP_ERR_INVALID_STATE;
}

/* Owner-task service: completion is deferred until confirmed backend cleanup. */
esp_err_t c3_native_iso_relay_poll(int64_t now_us)
{
    if (!is_owner()) return ESP_ERR_INVALID_STATE;
    /* Active reception has no sync command: avoid masking radio interrupts
     * just to discover an empty mailbox. Recheck after locking if pending. */
    if (atomic_load_explicit(&sync_mailbox,memory_order_acquire)==SYNC_PENDING) {
        portENTER_CRITICAL(&info_lock);
        if (sync_mailbox==SYNC_PENDING) {
            sync_result=sync_available && requested_sync_generation==sync_generation ?
                accept_sync(requested_sync_handle,requested_sync_timeout,requested_bis) : ESP_ERR_INVALID_STATE;
            sync_mailbox=SYNC_DONE;
        }
        portEXIT_CRITICAL(&info_lock);
    }
    unsigned queued=TERMINATE_QUEUED;
    if (atomic_compare_exchange_strong_explicit(&terminate_mailbox,&queued,
        TERMINATE_CLOSED,memory_order_acq_rel,memory_order_acquire)) {
        if (esp_ble_iso_big_terminate(&owned_big)!=ESP_OK) return ESP_ERR_INVALID_STATE;
    }
    /* Expiry wins over a queued path command: do not acknowledge a path
     * operation on a session that this poll is about to stop. */
    if ((big_pending || big_active) && !completion_reason) {
        int64_t deadline=big_pending ? sync_deadline_us :
            last_valid_us+(int64_t)session_timeout_ms*1000;
        if (now_us>=deadline) {
            atomic_store_explicit(&terminate_mailbox,TERMINATE_CLOSED,memory_order_release);
            completion_reason=BT_HCI_ERR_CONN_TIMEOUT;output_path=second_path=false;
            update_path_publication();
            (void)c3_bis_receiver_request_retire();
            return ESP_ERR_TIMEOUT;
        }
    }
    portENTER_CRITICAL(&info_lock);
    if (path_mailbox==PATH_PENDING) {
        path_result=(connected && !completion_reason) ? ESP_OK : ESP_ERR_INVALID_STATE;
        if (path_result==ESP_OK) {if(requested_second_path)second_path=requested_path;else output_path=published_path=requested_path;}
        path_mailbox=PATH_DONE;
    }
    portEXIT_CRITICAL(&info_lock);
    return completion_reason==BT_HCI_ERR_CONN_TIMEOUT ? ESP_ERR_TIMEOUT : ESP_OK;
}

bool c3_native_iso_relay_path_enabled(void)
{ return is_owner() && connected && output_path; }

/* Owner task shares the accepted native timeout with backend supervision.
 * No publication to foreign readers or controller-state access is needed. */
uint32_t c3_native_iso_relay_timeout_ms(void)
{ return is_owner() ? session_timeout_ms : 0u; }

esp_err_t c3_native_iso_relay_configure(const c3_biginfo_t *info)
{ return c3_native_iso_relay_configure_size(info,info ? info->max_sdu : 0); }

unsigned c3_native_iso_relay_channel_count(void){return is_owner() && bound_channel?(second_channel?2u:1u):0u;}
void c3_native_iso_relay_frame_bis(uint8_t bis,const c3_bis_receiver_frame_t *frame)
{
    if(bis==selected_bis){c3_native_iso_relay_frame(frame);return;}
    if(!is_owner() || bis!=2u || !second_channel || !frame ||
       (frame->valid && (!frame->payload || !frame->length || frame->length>configured_sdu)))return;
    if(!connected && big_pending && frame->valid){if(c3_native_iso_relay_connected()!=ESP_OK)return;}
    if(!connected)return;
    uint16_t sequence;if(!c3_bis_sdu_sequence_next(&second_sequence,frame->event_counter,&sequence)) {
        ++rx_stats[1].sequence_rejections;return;
    }
    observe_sdu(1,frame);
    if(frame->valid)last_valid_us=esp_timer_get_time();
    if(!second_path)return;
    uint32_t timestamp=0;
    bool timestamp_valid=frame_timestamp(frame,&timestamp);
    const esp_ble_iso_recv_info_t info={.ts=timestamp,.seq_num=sequence,
        .flags=(frame->valid?BT_ISO_FLAGS_VALID:BT_ISO_FLAGS_LOST) |
               (timestamp_valid?ESP_BLE_ISO_FLAGS_TS:0u)};
    observe_callback(1,&info,frame->valid?frame->length:0u);
    second_channel->ops->recv(second_channel,&info,frame->valid?frame->payload:NULL,frame->valid?frame->length:0u);
}

esp_err_t c3_native_receiver_get_rx_stats(const esp_ble_iso_chan_t *channel,
    c3_native_receiver_rx_stats_t *out)
{
    if(!channel || !out)return ESP_ERR_INVALID_ARG;
    if(!is_owner() || !configured)return ESP_ERR_INVALID_STATE;
    if(channel!=bound_channel && (!second_channel || channel!=second_channel))return ESP_ERR_INVALID_STATE;
    *out=rx_stats[channel==second_channel?1u:0u];
    return ESP_OK;
}
