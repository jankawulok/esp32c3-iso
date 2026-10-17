#!/usr/bin/env python3
"""Ideal periodic reservation/ACL phase model; not radio admission evidence.

Times are integer microseconds. ACL duration is a user-supplied occupancy budget,
not a packet-airtime estimate. Guards expand the BIS reservation on both sides.
No drift, jitter, controller setup, retransmission or connection update is modeled.
"""
import argparse
import json
import math


def analyze(period, reservation, acl_interval, acl_duration, guard):
    if min(period, reservation, acl_interval, acl_duration) <= 0 or guard < 0:
        raise ValueError('periods/durations must be positive; guard must be nonnegative')
    if reservation > period:
        raise ValueError('reservation cannot exceed BIS period')
    # ACL phases repeat after period/gcd(interval,period) ACL events.
    stride = math.gcd(period, acl_interval)
    cycle = period // stride
    # Each phase orbit consists of residue + k*stride. An ideal ACL event fits
    # only when its complete occupancy stays inside the guarded free interval.
    low, high = reservation + guard, period - guard - acl_duration
    safe_residues = [r for r in range(stride)
                     if low <= r and r + (cycle-1)*stride <= high]
    return {'model': 'ideal_only_no_hardware_admission',
            'bis_period_us': period, 'reservation_us': reservation,
            'guard_each_edge_us': guard,
            'free_gap_us': max(0, period-reservation-2*guard),
            'acl_interval_us': acl_interval, 'acl_occupancy_us': acl_duration,
            'acl_events_per_phase_cycle': cycle,
            'phase_cycle_us': math.lcm(period, acl_interval),
            'safe_start_phases_on_1us_grid': len(safe_residues)*cycle,
            'total_start_phases': period,
            'first_safe_phase_us': safe_residues[0] if safe_residues else None}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--period-us', type=int, default=10000)
    p.add_argument('--reservation-us', type=int, default=9000)
    p.add_argument('--acl-interval-us', type=int, required=True)
    p.add_argument('--acl-occupancy-us', type=int, required=True)
    p.add_argument('--guard-us', type=int, default=0)
    a=p.parse_args()
    try:
        result=analyze(a.period_us,a.reservation_us,a.acl_interval_us,a.acl_occupancy_us,a.guard_us)
    except ValueError as e:
        p.error(str(e))
    print(json.dumps(result,indent=2))

if __name__ == '__main__':
    main()
