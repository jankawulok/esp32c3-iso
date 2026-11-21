#!/usr/bin/env python3
"""Check bounded split-BIS policy and native descriptor retirement receipts."""
import argparse
from pathlib import Path
import re


def require(ok, message):
    if not ok:
        raise SystemExit(f"FAIL: {message}")


def last(capture, pattern, name):
    matches = list(re.finditer(pattern, capture))
    require(matches, f"missing {name} receipt")
    return tuple(map(int, matches[-1].groups()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--dispatch-receipt", action="store_true",
                        help="require per-start policy identity and overlap counters")
    parser.add_argument("--min-groups", type=int, default=1)
    parser.add_argument("--iso-owner", action="store_true",
                        help="require the encoded example's final ISO owner teardown receipt")
    parser.add_argument("--submit-timing", action="store_true",
                        help="require valid per-slot submission timestamps")
    hus_mode = parser.add_mutually_exclusive_group()
    hus_mode.add_argument("--one-hus-start", action="store_true")
    hus_mode.add_argument("--hus-starts", type=int, help="require this many custom starts and retirements")
    parser.add_argument("--hus-tails", action="store_true",
                        help="require custom tail dispatch with a prior lease outstanding")
    hus_mode.add_argument("--hus-min-percent", type=int,
                          help="minimum percentage of all started jobs using custom HUS")
    parser.add_argument("--hus-final-group", action="store_true",
                        help="require custom HUS execution in the final committed group")
    parser.add_argument("--hus-timer-observe", action="store_true",
                        help="require matching timer readbacks after custom starts")
    rearm_mode = parser.add_mutually_exclusive_group()
    rearm_mode.add_argument("--hus-custom-rearms", type=int,
                        help="require this many confirmed component timer rearm decisions")
    rearm_mode.add_argument("--hus-rearm-all", action="store_true",
                            help="require a confirmed component rearm after every custom start")
    parser.add_argument("--publication-identity", action="store_true",
                        help="require readback identity for every split publication")
    parser.add_argument("--publication-hardware", action="store_true",
                        help="require timing and backing readback for every publication")
    parser.add_argument("--publication-gated", action="store_true",
                        help="require every confirmed publication to have passed the commit gate")
    parser.add_argument("--publication-slots", action="store_true",
                        help="require retirement of every committed hardware slot lease")
    parser.add_argument("--publication-admission", action="store_true",
                        help="require free-slot admission for every retired lease")
    parser.add_argument("--publication-backing", action="store_true",
                        help="require clean activity backing leases")
    parser.add_argument("--isolated-queue", action="store_true",
                        help="require all observed retirements to belong to the test jobs")
    args = parser.parse_args()
    require(not args.publication_backing or args.publication_admission,
            "backing leases require publication admission evidence")
    require(not args.publication_admission or args.publication_slots,
            "publication admission requires slot lifetime evidence")
    require(not args.publication_slots or args.publication_gated,
            "slot retirement requires gated publication evidence")
    require(not args.publication_gated or args.publication_hardware,
            "gated publication requires hardware publication evidence")
    require(not args.publication_hardware or args.publication_identity,
            "hardware publication requires software publication identity")
    require(not args.hus_rearm_all or args.hus_timer_observe,
            "full rearm coverage requires timer observations")
    require(args.hus_custom_rearms is None or
            (args.hus_custom_rearms > 0 and args.hus_timer_observe),
            "custom rearm count requires timer observations and a positive count")
    require(not args.publication_identity or args.submit_timing,
            "publication identity requires submission timing receipts")
    require(args.min_groups > 0, "minimum group count must be positive")
    capture = args.capture.read_text(errors="replace")
    require(not re.search(
        r"Guru Meditation|BLE assert|assert failed|watchdog got triggered|"
        r"ownership retained|Native completion failed|retained BB error irq=", capture),
        "controller fault or retained ownership")
    batches, omitted, bad = last(
        capture, r"c3_iso_dispatch: batches=(\d+) omitted=(\d+) bad=(\d+)", "custom policy")
    groups, starts, releases, rejected, fault = last(
        capture, r"c3_split_radio: groups=(\d+) starts=(\d+) releases=(\d+) rejected=(\d+)"
        r"[^\r\n]*? fault=(\d+)", "native split lifecycle")
    retired, queue_bad = last(
        capture, r"c3_radio_jobs: matched queue retired=(\d+) bad=(\d+)", "descriptor retirement")
    clean, = last(capture, r"RX session cleanup receipt: clean=(\d+)", "session cleanup")
    require(groups >= args.min_groups and batches >= groups and not (bad or rejected or fault),
            "insufficient committed groups or a scheduler fault")
    require(starts == releases > 0, "started split reservations were not all released")
    require(retired >= releases and not queue_bad, "native descriptor retirement is incomplete")
    require(clean == 1, "receiver cleanup was unconfirmed")
    if args.iso_owner:
        owner_clean, startup, discovery, stream, path, retire, disabled = last(
            capture, r"iso_receiver: owner returned clean=(\d+) stage=\d+ startup=(-?\d+) "
            r"discovery=(-?\d+) stream=(-?\d+) path=(-?\d+) retire=(-?\d+) disable=(\d+)",
            "ISO owner teardown")
        require(owner_clean == disabled == 1 and not (startup or discovery or stream or path or retire),
                "ISO owner teardown was unconfirmed")
    if args.dispatch_receipt:
        checked, overlap, start_bad = last(
            capture, r"c3_iso_dispatch: starts_checked=(\d+) overlap=(\d+) start_bad=(\d+)",
            "dispatch identity")
        require(checked == starts and overlap <= checked and not start_bad,
                "dispatch identity or overlap counters are inconsistent")
        print(f"PASS: policy identity checked for {checked} starts, overlap={overlap}")
    expected_hus = 1 if args.one_hus_start else args.hus_starts
    min_percent = args.hus_min_percent
    check_hus = expected_hus is not None or min_percent is not None
    require(not (args.hus_tails or args.hus_final_group or args.hus_timer_observe) or check_hus,
            "HUS tail, final group and timer checks require a HUS count or percentage")
    if min_percent is not None:
        require(1 <= min_percent <= 100, "minimum custom percentage must be in 1..100")
    if check_hus:
        attempts, custom, fallback, installed, token, released = last(
            capture, r"c3_split_hus: attempts=([0-9]+) starts=([0-9]+) fallback=([0-9]+) "
            r"installed=([0-9]+) token=([0-9]+) released=([0-9]+)", "one-shot HUS start")
        require(attempts == custom == released and 0 < custom <= starts and
                not (fallback or installed) and token > 0,
                "custom HUS starts or matched retirements were unconfirmed")
        if expected_hus is not None:
            require(custom == expected_hus, "wrong custom HUS start count")
        if min_percent is not None:
            require(custom * 100 >= starts * min_percent, "insufficient custom HUS coverage")
            print(f"PASS: custom HUS coverage {custom}/{starts} ({custom / starts:.1%})")
        print(f"PASS: custom HUS starts/retired={custom}/{released}, "
              f"last token={token}, stock route restored")
    if args.hus_tails:
        tails, overlap = last(
            capture, r"c3_split_hus: [^\r\n]* tails=([0-9]+) overlap=([0-9]+)",
            "custom HUS tails")
        require(0 < overlap <= tails < custom, "no verified overlapping custom tail starts")
        print(f"PASS: custom HUS tails={tails}, prior leases outstanding={overlap}")
    if args.hus_final_group:
        last_group, = last(capture, r"c3_split_hus: last_custom_group=(\d+)", "last custom group")
        require(last_group == groups, "custom HUS did not reach the final group")
    if args.hus_timer_observe:
        head, empty, skipped, mismatch = last(
            capture, r"c3_split_hus: timer match_head=(\d+) match_empty=(\d+) "
            r"skipped=(\d+) mismatch=(\d+)", "HUS timer readback")
        require(head > 0 and empty > 0 and head + empty + skipped == custom and not mismatch,
                "HUS timer readback was incomplete or mismatched")
        print(f"PASS: HUS timer readback head={head} empty={empty} skipped={skipped}")
        rearm_count = custom if args.hus_rearm_all else args.hus_custom_rearms
        if rearm_count is not None:
            custom_head, custom_empty = last(
                capture, r"c3_split_hus: custom rearm head=(\d+) empty=(\d+)",
                "custom HUS rearm")
            require(0 < custom_head <= head and 0 < custom_empty <= empty and
                    custom_head + custom_empty == rearm_count,
                    "confirmed custom HUS rearm count or coverage did not match")
            print(f"PASS: custom HUS rearm head={custom_head} empty={custom_empty}")
    if args.submit_timing:
        slots = {}
        for slot, count, late, invalid, minimum, maximum in re.findall(
                r"c3_iso_submit: slot=([0-6]) confirmed=([0-9]+) late=([0-9]+) "
                r"invalid=([0-9]+) lead_hus=(-?[0-9]+)/(-?[0-9]+)", capture):
            slots[int(slot)] = tuple(map(int, (count, late, invalid, minimum, maximum)))
        require(len(slots) == 7, "missing submission timing slots")
        require(all(not invalid and late <= count and minimum <= maximum
                    for count, late, invalid, minimum, maximum in slots.values()),
                "invalid submission timestamp receipt")
        require(sum(row[0] for row in slots.values()) >= releases,
                "insufficient confirmed submission timestamps")
        print(f"Submission lead minimum={min(row[3] for row in slots.values() if row[0])} HUS, "
              f"late={sum(row[1] for row in slots.values())}")
    if args.publication_identity:
        match, mismatch = last(capture, r"c3_iso_submit: publication match=(\d+) mismatch=(\d+)",
                               "publication identity")
        # The initial native BIG group publishes descriptors before split begins.
        require(match == sum(row[0] for row in slots.values()) and not mismatch,
                "programmer entry identity did not match")
        print(f"PASS: programmer identity matched {match} confirmed publications")
    if args.publication_hardware:
        hw_match, hw_bad, unavailable = last(
            capture, r"c3_iso_submit: hardware publication match=(\d+) mismatch=(\d+) unavailable=(\d+)",
            "hardware publication")
        require(hw_match == match and not (hw_bad or unavailable),
                "hardware publication evidence incomplete or mismatched")
        print(f"PASS: hardware descriptor timing and backing matched {hw_match} publications")
    if args.publication_gated:
        committed, = last(capture, r"c3_iso_submit: gated publication committed=(\d+)",
                          "gated job commit")
        require(committed == hw_match, "programmer publication gate did not cover all commits")
        print(f"PASS: publication gate confirmed {committed} job commits")
    if args.publication_slots:
        slot_commits, slot_retires = last(
            capture, r"c3_iso_submit: gated publication committed=(\d+) slot_retired=(\d+)",
            "slot ownership")
        require(slot_commits == slot_retires == committed and slot_retires <= retired,
                "programmer slot ownership did not retire")
        print(f"PASS: {slot_retires} exact programmer slot leases retired")
    if args.publication_admission:
        accepted, refused = last(
            capture, r"c3_iso_submit: publication admission accepted=(\d+) refused=(\d+)",
            "publication admission")
        require(accepted == slot_retires and not refused,
                "publication admission is incomplete or reported refusals")
        print(f"PASS: {accepted} publications admitted to free slots")
    if args.publication_backing:
        backing_refused, held_words = last(
            capture, r"c3_iso_submit: publication backing refused=(\d+) held_words=(\d+)",
            "backing lease")
        require(not (backing_refused or held_words),
                "backing ownership reported refusals or outstanding leases")
        print("PASS: no backing ownership refusals or outstanding leases")
    if args.isolated_queue:
        job, other = last(
            capture, r"c3_rx_params: queue scope job=(\d+) other=(\d+) last_other_callback=[0-9a-fA-F]+",
            "queue scope")
        require(job == retired and not other,
                "isolated queue retirement count differs or another producer was observed")
        print(f"PASS: all {job} observed retirements belonged to test jobs")
    print(f"PASS: policy groups={groups}/{batches}, omitted={omitted}, "
          f"native starts/releases={starts}/{releases}, queue retirements={retired}, cleanup=clean")


if __name__ == "__main__":
    main()
