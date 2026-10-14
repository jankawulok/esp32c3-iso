#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>
/* Four-slot SPSC queue: GAP host is sole producer, acquisition drain sole
 * consumer. Zero initialize before startup; reset/drain only with producer
 * excluded. Release tail only after parsing/logging its record. No allocation. */
typedef struct {
    int64_t timestamp_us;
    uint16_t handle,length;
    int8_t rssi;
    uint8_t status,copied;
    uint32_t sequence,epoch;
    uint8_t data[255];
} c3_bis_periodic_report_t;
typedef struct {
    c3_bis_periodic_report_t records[4];
    atomic_uint head,tail,dropped;
} c3_bis_periodic_reports_t;
struct ble_gap_event;
/* Copies borrowed public NimBLE report data; caller supplies sequence (including
 * drops), sync epoch and timestamp. False leaves queued records unchanged. */
bool c3_bis_periodic_reports_publish(c3_bis_periodic_reports_t *,
    const struct ble_gap_event *,uint32_t sequence,uint32_t epoch,int64_t timestamp_us);

/* Extended announcements: complete payloads up to192 bytes only, matching
 * existing acquisition policy. Longer/fragmented reports retain metadata but
 * copied=0. Same SPSC ownership/lifetime contract as periodic reports. */
typedef struct {
    uint8_t address[6],address_type,sid;
    uint16_t periodic_interval;
    uint8_t primary_phy,secondary_phy;
    int8_t rssi;
    uint8_t status,copied,data[192];
} c3_bis_announcement_t;
typedef struct {
    c3_bis_announcement_t records[4];
    atomic_uint head,tail,dropped;
} c3_bis_announcements_t;
bool c3_bis_announcements_publish(c3_bis_announcements_t *,
                                  const struct ble_gap_event *);
