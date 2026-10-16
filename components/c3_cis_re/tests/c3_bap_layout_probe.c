/* Compile-only evidence for pinned H4 data-path accesses vs C3 SDK types.
 * Not linked into firmware; no opaque endpoint layouts or controller ABI. */
#include <stddef.h>
#include <zephyr/bluetooth/audio/audio.h>
#include "esp_ble_iso_common_api.h"
_Static_assert(offsetof(struct bt_audio_codec_cfg,path_id)==0,"codec path");
_Static_assert(offsetof(struct bt_audio_codec_cfg,ctlr_transcode)==1,"transcode");
_Static_assert(offsetof(struct bt_audio_codec_cfg,id)==12,"codec ID");
_Static_assert(offsetof(struct bt_audio_codec_cfg,cid)==14,"codec CID");
_Static_assert(offsetof(struct bt_audio_codec_cfg,vid)==16,"codec VID");
_Static_assert(offsetof(struct bt_audio_codec_cfg,data_len)==20,"codec data length");
_Static_assert(offsetof(struct bt_audio_codec_cfg,data)==24,"codec data pointer");
_Static_assert(offsetof(struct bt_iso_chan_path,pid)==0,"path ID");
_Static_assert(offsetof(struct bt_iso_chan_path,format)==1,"path format");
_Static_assert(offsetof(struct bt_iso_chan_path,cid)==2,"path CID");
_Static_assert(offsetof(struct bt_iso_chan_path,vid)==4,"path VID");
_Static_assert(offsetof(struct bt_iso_chan_path,delay)==8,"path delay");
_Static_assert(offsetof(struct bt_iso_chan_path,cc_len)==12,"path config length");
_Static_assert(offsetof(struct bt_iso_chan_path,cc)==16,"path config pointer");
_Static_assert(ESP_BLE_ISO_DATA_PATH_HCI==0,"HCI PID");
_Static_assert(ESP_BLE_ISO_CODING_FORMAT_TRANSPARENT==3,"transparent coding");
