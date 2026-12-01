#include "c3_acl_epoch.h"
#include "c3_acl_protection.h"
#include "c3_bis_plan.h"
#include "c3_iso_scheduler.h"
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    unsigned events;
    unsigned bis1;
    unsigned bis2;
    unsigned pairs;
    unsigned bis2_copy[3];
    uint32_t min_final_lead_hus;
} sim_result_t;

static sim_result_t simulate(bool recovery, uint32_t req_lead_hus, uint32_t first_req_lead_hus,
                             uint32_t acl_interval_ms, uint32_t turnaround_us)
{
    const c3_biginfo_t info = {
        .seed_access_address = 0x54f7104fu,
        .base_crc_init = 0x0d56u,
        .channel_map = {0xffu, 0xffu, 0xffu, 0xffu, 0x1fu},
        .offset = 61u,
        .offset_units = 0u,
        .iso_interval = 8u, /* 10 ms = 20,000 HUS */
        .num_bis = 2u,
        .nse = 3u,
        .bn = 1u,
        .irc = 3u,
        .pto = 0u,
        .phy = 1u,
        .framed = 0u,
        .bis_spacing_us = 3594u, /* 7,188 HUS */
        .sub_interval_us = 1198u, /* 2,396 HUS */
        .max_pdu = 251u,
        .max_sdu = 251u,
        .sdu_interval_us = 10000u,
        .payload_count = 619860u,
    };

    c3_bis_plan_t base_plans[2];
    uint64_t now = 1000000u;
    assert(c3_bis_plan_build_index(&info, now, 1u, &base_plans[0]));
    assert(c3_bis_plan_build_index(&info, now, 2u, &base_plans[1]));

    const uint64_t interval_hus = (uint64_t)info.iso_interval * 2500u;
    const uint64_t sim_end = now + 200u * interval_hus;
    const uint64_t acl_interval_hus = (uint64_t)acl_interval_ms * 2000u;
    const uint32_t acl_duration_hus = 2500u;
    const uint32_t setup_hus = 1000u;
    const uint32_t tail_hus = 1000u;
    const uint32_t guard_lead_hus = 3075u;
    const uint32_t age_hus = 600u;
    const uint32_t turnaround_hus = turnaround_us * 2u;
    const uint16_t handle = 1u;

    uint64_t acl_start = now + 18000u;
    bool have_prev[2] = {false, false};
    uint64_t prev_payload[2] = {0u, 0u};
    uint64_t last_bis1_payload = UINT64_MAX;
    uint8_t next_bis = 1u;
    uint32_t generation = 0u;
    sim_result_t res = {.min_final_lead_hus = UINT32_MAX};

    while (now < sim_end) {
        while (true) {
            uint64_t after_acl = (acl_start + acl_duration_hus + tail_hus) % C3_BT_CLOCK_WRAP_HUS;
            uint64_t d = (now + C3_BT_CLOCK_WRAP_HUS - after_acl) % C3_BT_CLOCK_WRAP_HUS;
            if (d < C3_BT_CLOCK_WRAP_HUS / 2u) {
                acl_start = (acl_start + acl_interval_hus) % C3_BT_CLOCK_WRAP_HUS;
            } else {
                break;
            }
        }

        uint64_t protected_start = (acl_start + C3_BT_CLOCK_WRAP_HUS - setup_hus) % C3_BT_CLOCK_WRAP_HUS;
        uint64_t to_prot = (protected_start + C3_BT_CLOCK_WRAP_HUS - now) % C3_BT_CLOCK_WRAP_HUS;
        if (to_prot == 0u || to_prot >= C3_BT_CLOCK_WRAP_HUS / 2u) {
            now = (acl_start + acl_duration_hus + tail_hus) % C3_BT_CLOCK_WRAP_HUS;
            continue;
        }

        c3_bis_plan_t selected_plan;
        uint8_t selected_copy = 0u;
        bool has_req = false;

        if (recovery) {
            c3_bis_plan_t cands[2] = {base_plans[next_bis - 1u], base_plans[(next_bis == 1u ? 2u : 1u) - 1u]};
            has_req = c3_bis_plan_select_receive(&info, cands, 2u, now, req_lead_hus,
                                                 have_prev, prev_payload, &selected_plan, &selected_copy);
        } else {
            selected_plan = base_plans[next_bis - 1u];
            if (c3_bis_plan_advance_remaining(&selected_plan, &info, now, first_req_lead_hus,
                                              have_prev[next_bis - 1u], prev_payload[next_bis - 1u])) {
                for (unsigned i = 0u; i < selected_plan.count; ++i) {
                    uint64_t target = (selected_plan.start_hus[i] + C3_BT_CLOCK_WRAP_HUS - 500u) % C3_BT_CLOCK_WRAP_HUS;
                    uint64_t lead = (target + C3_BT_CLOCK_WRAP_HUS - now) % C3_BT_CLOCK_WRAP_HUS;
                    if (lead >= req_lead_hus && lead < C3_BT_CLOCK_WRAP_HUS / 2u) {
                        selected_copy = (uint8_t)i;
                        has_req = true;
                        break;
                    }
                }
            }
        }

        if (!has_req) {
            now += 200u;
            continue;
        }

        uint64_t req_start = (selected_plan.start_hus[selected_copy] + C3_BT_CLOCK_WRAP_HUS - 500u) % C3_BT_CLOCK_WRAP_HUS;
        c3_iso_sched_request_t req = {
            .start_hus = req_start,
            .duration_hus = 3000u,
            .payload_count = selected_plan.payload_count,
            .token = 1u,
            .bis = selected_plan.bis_index,
            .copy = selected_copy,
            .priority = 0u,
        };

        c3_iso_scheduler_t model = {0};
        c3_iso_scheduler_t workspace;
        if (++generation == 0u) {
            ++generation;
        }
        assert(c3_iso_scheduler_load_workspace(&model, generation, &req, 1u, NULL, 0u, now, guard_lead_hus, &workspace));

        uint32_t ticket = 0u;
        assert(c3_acl_epoch_current(&ticket));
        c3_acl_timing_snapshot_t snap = {
            .identity = {
                .manager = 0x3fc90000u,
                .link_env = 0x3fc91000u,
                .record = 0x3fc92000u,
                .arbiter_pending = 0x3fc91000u,
                .link_mask = (uint16_t)(1u << handle),
                .record_id = (uint16_t)(0x0800u | handle),
                .link_id = (uint8_t)handle,
                .count = 2u,
                .flags = C3_COEX_ID_MANAGER | C3_COEX_ID_LINK | C3_COEX_ID_RECORD,
                .states = {0u, 9u},
            },
            .lifecycle_epoch = ticket,
            .captured_coarse = (uint32_t)(now / 625u),
            .captured_fine = (uint32_t)(now % 625u),
            .scheduled_coarse = (uint32_t)(acl_start / 625u),
            .scheduled_fine = (uint32_t)(acl_start % 625u),
            .duration_hus = acl_duration_hus,
            .start_callback = 1u,
            .cancel_callback = 1u,
            .frame_callback = 1u,
        };

        c3_acl_admission_result_t admit1 = c3_acl_protection_check_before_anchor(
            &model, generation, &snap, &snap, handle, now, 2000u, setup_hus, tail_hus, guard_lead_hus);
        if (admit1 == C3_ACL_ADMIT_OVERLAP || admit1 == C3_ACL_ADMIT_CUTOFF) {
            /* Blocked by upcoming ACL: wake right after ACL event ends. */
            now = (acl_start + acl_duration_hus + tail_hus) % C3_BT_CLOCK_WRAP_HUS;
            continue;
        }
        assert(admit1 == C3_ACL_ADMIT_OK);

        /* Simulate noop_try final check after age_hus preparation latency. */
        uint64_t now_final = (now + age_hus) % C3_BT_CLOCK_WRAP_HUS;
        c3_acl_admission_result_t admit2 = c3_acl_protection_check_before_anchor(
            &model, generation, &snap, &snap, handle, now_final, 2000u, setup_hus, tail_hus, guard_lead_hus);
        if (admit2 != C3_ACL_ADMIT_OK) {
            now = now_final;
            continue;
        }

        uint64_t final_lead = (req_start + C3_BT_CLOCK_WRAP_HUS - now_final) % C3_BT_CLOCK_WRAP_HUS;
        if ((uint32_t)final_lead < res.min_final_lead_hus) {
            res.min_final_lead_hus = (uint32_t)final_lead;
        }

        /* Packet is received at selected_plan.start_hus[selected_copy]. */
        unsigned b = selected_plan.bis_index - 1u;
        prev_payload[b] = selected_plan.payload_count;
        have_prev[b] = true;
        ++res.events;
        if (b == 0u) {
            ++res.bis1;
            last_bis1_payload = selected_plan.payload_count;
        } else {
            ++res.bis2;
            if (selected_copy < 3u) {
                ++res.bis2_copy[selected_copy];
            }
            if (selected_plan.payload_count == last_bis1_payload) {
                ++res.pairs;
            }
        }
        next_bis = (selected_plan.bis_index == 1u) ? 2u : 1u;
        now = selected_plan.start_hus[selected_copy] + turnaround_hus;
    }

    return res;
}

static sim_result_t simulate_isr_chain(uint32_t req_lead_hus, uint32_t first_req_lead_hus,
                                       uint32_t acl_interval_ms, uint32_t turnaround_us)
{
    const c3_biginfo_t info = {
        .seed_access_address = 0x54f7104fu,
        .base_crc_init = 0x0d56u,
        .channel_map = {0xffu, 0xffu, 0xffu, 0xffu, 0x1fu},
        .offset = 61u,
        .offset_units = 0u,
        .iso_interval = 8u,
        .num_bis = 2u,
        .nse = 3u,
        .bn = 1u,
        .irc = 3u,
        .pto = 0u,
        .phy = 1u,
        .framed = 0u,
        .bis_spacing_us = 3594u,
        .sub_interval_us = 1198u,
        .max_pdu = 251u,
        .max_sdu = 251u,
        .sdu_interval_us = 10000u,
        .payload_count = 619860u,
    };

    c3_bis_plan_t base_plans[2];
    uint64_t now = 1000000u;
    assert(c3_bis_plan_build_index(&info, now, 1u, &base_plans[0]));
    assert(c3_bis_plan_build_index(&info, now, 2u, &base_plans[1]));

    const uint64_t interval_hus = (uint64_t)info.iso_interval * 2500u;
    const uint64_t sim_end = now + 200u * interval_hus;
    const uint64_t acl_interval_hus = (uint64_t)acl_interval_ms * 2000u;
    const uint32_t acl_duration_hus = 2500u;
    const uint32_t setup_hus = 1000u;
    const uint32_t tail_hus = 1000u;
    const uint32_t guard_lead_hus = 3075u;
    const uint32_t age_hus = 600u;
    const uint32_t turnaround_hus = turnaround_us * 2u;
    const uint16_t handle = 1u;

    uint64_t acl_start = now + 18000u;
    bool have_prev[2] = {false, false};
    uint64_t prev_payload[2] = {0u, 0u};
    uint64_t last_bis1_payload = UINT64_MAX;
    uint8_t next_bis = 1u;
    uint32_t generation = 0u;
    sim_result_t res = {.min_final_lead_hus = UINT32_MAX};

    while (now < sim_end) {
        while (true) {
            uint64_t after_acl = (acl_start + acl_duration_hus + tail_hus) % C3_BT_CLOCK_WRAP_HUS;
            uint64_t d = (now + C3_BT_CLOCK_WRAP_HUS - after_acl) % C3_BT_CLOCK_WRAP_HUS;
            if (d < C3_BT_CLOCK_WRAP_HUS / 2u) {
                acl_start = (acl_start + acl_interval_hus) % C3_BT_CLOCK_WRAP_HUS;
            } else {
                break;
            }
        }

        uint64_t protected_start = (acl_start + C3_BT_CLOCK_WRAP_HUS - setup_hus) % C3_BT_CLOCK_WRAP_HUS;
        uint64_t to_prot = (protected_start + C3_BT_CLOCK_WRAP_HUS - now) % C3_BT_CLOCK_WRAP_HUS;
        if (to_prot == 0u || to_prot >= C3_BT_CLOCK_WRAP_HUS / 2u) {
            now = (acl_start + acl_duration_hus + tail_hus) % C3_BT_CLOCK_WRAP_HUS;
            continue;
        }

        c3_bis_plan_t cands[2] = {base_plans[next_bis - 1u], base_plans[(next_bis == 1u ? 2u : 1u) - 1u]};
        c3_bis_plan_t sel1;
        uint8_t copy1 = 0u;
        if (!c3_bis_plan_select_receive(&info, cands, 2u, now, first_req_lead_hus,
                                        have_prev, prev_payload, &sel1, &copy1)) {
            now += 200u;
            continue;
        }

        c3_iso_sched_request_t reqs[2] = {{
            .start_hus = (sel1.start_hus[copy1] + C3_BT_CLOCK_WRAP_HUS - 500u) % C3_BT_CLOCK_WRAP_HUS,
            .duration_hus = 3000u,
            .payload_count = sel1.payload_count,
            .token = 1u,
            .bis = sel1.bis_index,
            .copy = copy1,
        }};
        c3_bis_plan_t sel2 = base_plans[1];
        uint8_t copy2 = 0u;
        unsigned count = 1u;
        if (sel1.bis_index == 1u &&
            c3_bis_plan_advance_remaining(&sel2, &info, sel1.start_hus[copy1], 0u, false, 0u) &&
            sel2.payload_count == sel1.payload_count &&
            !(have_prev[1] && prev_payload[1] == sel2.payload_count)) {
            for (unsigned i = 0u; i < sel2.count; ++i) {
                uint64_t target2 = (sel2.start_hus[i] + C3_BT_CLOCK_WRAP_HUS - 500u) % C3_BT_CLOCK_WRAP_HUS;
                uint64_t dist = (target2 + C3_BT_CLOCK_WRAP_HUS - reqs[0].start_hus) % C3_BT_CLOCK_WRAP_HUS;
                if (dist >= 3000u && dist <= 17000u) {
                    copy2 = (uint8_t)i;
                    reqs[1] = (c3_iso_sched_request_t){
                        .start_hus = target2,
                        .duration_hus = 3000u,
                        .payload_count = sel2.payload_count,
                        .token = 2u,
                        .bis = 2u,
                        .copy = copy2,
                    };
                    count = 2u;
                    break;
                }
            }
        }
        (void)req_lead_hus;

        c3_iso_scheduler_t model = {0};
        c3_iso_scheduler_t workspace;
        if (++generation == 0u) {
            ++generation;
        }
        assert(c3_iso_scheduler_load_workspace(&model, generation, reqs, count, NULL, 0u, now, guard_lead_hus, &workspace));

        uint32_t ticket = 0u;
        assert(c3_acl_epoch_current(&ticket));
        c3_acl_timing_snapshot_t snap = {
            .identity = {
                .manager = 0x3fc90000u,
                .link_env = 0x3fc91000u,
                .record = 0x3fc92000u,
                .arbiter_pending = 0x3fc91000u,
                .link_mask = (uint16_t)(1u << handle),
                .record_id = (uint16_t)(0x0800u | handle),
                .link_id = (uint8_t)handle,
                .count = 2u,
                .flags = C3_COEX_ID_MANAGER | C3_COEX_ID_LINK | C3_COEX_ID_RECORD,
                .states = {0u, 9u},
            },
            .lifecycle_epoch = ticket,
            .captured_coarse = (uint32_t)(now / 625u),
            .captured_fine = (uint32_t)(now % 625u),
            .scheduled_coarse = (uint32_t)(acl_start / 625u),
            .scheduled_fine = (uint32_t)(acl_start % 625u),
            .duration_hus = acl_duration_hus,
            .start_callback = 1u,
            .cancel_callback = 1u,
            .frame_callback = 1u,
        };

        c3_acl_admission_result_t admit1 = c3_acl_protection_check_before_anchor(
            &model, generation, &snap, &snap, handle, now, 2000u, setup_hus, tail_hus, guard_lead_hus);
        if (admit1 != C3_ACL_ADMIT_OK && count == 2u) {
            count = 1u;
            if (++generation == 0u) {
                ++generation;
            }
            assert(c3_iso_scheduler_load_workspace(&model, generation, &reqs[0], 1u, NULL, 0u, now, guard_lead_hus, &workspace));
            admit1 = c3_acl_protection_check_before_anchor(
                &model, generation, &snap, &snap, handle, now, 2000u, setup_hus, tail_hus, guard_lead_hus);
        }
        if (admit1 == C3_ACL_ADMIT_OVERLAP || admit1 == C3_ACL_ADMIT_CUTOFF) {
            now = (acl_start + acl_duration_hus + tail_hus) % C3_BT_CLOCK_WRAP_HUS;
            continue;
        }
        assert(admit1 == C3_ACL_ADMIT_OK);

        uint64_t now_final = (now + age_hus) % C3_BT_CLOCK_WRAP_HUS;
        c3_acl_admission_result_t admit2 = c3_acl_protection_check_before_anchor(
            &model, generation, &snap, &snap, handle, now_final, 2000u, setup_hus, tail_hus, guard_lead_hus);
        if (admit2 != C3_ACL_ADMIT_OK) {
            now = now_final;
            continue;
        }

        uint64_t final_lead = (reqs[0].start_hus + C3_BT_CLOCK_WRAP_HUS - now_final) % C3_BT_CLOCK_WRAP_HUS;
        if ((uint32_t)final_lead < res.min_final_lead_hus) {
            res.min_final_lead_hus = (uint32_t)final_lead;
        }

        unsigned b1 = sel1.bis_index - 1u;
        prev_payload[b1] = sel1.payload_count;
        have_prev[b1] = true;
        ++res.events;
        if (b1 == 0u) {
            ++res.bis1;
            last_bis1_payload = sel1.payload_count;
        } else {
            ++res.bis2;
            if (copy1 < 3u) {
                ++res.bis2_copy[copy1];
            }
            if (sel1.payload_count == last_bis1_payload) {
                ++res.pairs;
            }
        }

        if (count == 2u) {
            prev_payload[1] = sel2.payload_count;
            have_prev[1] = true;
            ++res.events;
            ++res.bis2;
            if (copy2 < 3u) {
                ++res.bis2_copy[copy2];
            }
            if (sel2.payload_count == last_bis1_payload) {
                ++res.pairs;
            }
            next_bis = 1u;
            now = sel2.start_hus[copy2] + turnaround_hus;
        } else {
            next_bis = (sel1.bis_index == 1u) ? 2u : 1u;
            now = sel1.start_hus[copy1] + turnaround_hus;
        }
    }
    return res;
}

int main(void)
{
    printf("mode  acl_ms turn_us  events bis1 bis2 pairs  b2_c1/c2/c3  min_lead_hus\n");
    const uint32_t turns[] = {800u, 1200u, 1600u, 2000u, 2400u, 2800u, 3200u, 3600u};
    for (unsigned ti = 0u; ti < sizeof(turns) / sizeof(turns[0]); ++ti) {
        sim_result_t alt = simulate(false, 5000u, 5500u, 300u, turns[ti]);
        sim_result_t rec = simulate(true, 5000u, 5500u, 300u, turns[ti]);
        sim_result_t chn = simulate_isr_chain(5000u, 5000u, 300u, turns[ti]);
        printf("alt5k  300    %4u    %4u   %3u  %3u  %3u   %3u/%3u/%3u    %4u\n",
               turns[ti], alt.events, alt.bis1, alt.bis2, alt.pairs,
               alt.bis2_copy[0], alt.bis2_copy[1], alt.bis2_copy[2], alt.min_final_lead_hus);
        printf("rec5k  300    %4u    %4u   %3u  %3u  %3u   %3u/%3u/%3u    %4u\n",
               turns[ti], rec.events, rec.bis1, rec.bis2, rec.pairs,
               rec.bis2_copy[0], rec.bis2_copy[1], rec.bis2_copy[2], rec.min_final_lead_hus);
        printf("chain  300    %4u    %4u   %3u  %3u  %3u   %3u/%3u/%3u    %4u\n",
               turns[ti], chn.events, chn.bis1, chn.bis2, chn.pairs,
               chn.bis2_copy[0], chn.bis2_copy[1], chn.bis2_copy[2], chn.min_final_lead_hus);
    }

    sim_result_t slow_alt = simulate(false, 5000u, 5500u, 300u, 3600u);
    assert(slow_alt.pairs == 0u);
    assert(slow_alt.events >= 195u && slow_alt.events <= 205u);
    assert(slow_alt.min_final_lead_hus >= 3075u);

    sim_result_t chain_slow = simulate_isr_chain(5000u, 5000u, 300u, 3600u);
    assert(chain_slow.events >= 385u);
    assert(chain_slow.pairs >= 188u);
    assert(chain_slow.bis2_copy[0] >= 180u);
    assert(chain_slow.min_final_lead_hus >= 3075u);

    sim_result_t fast2000 = simulate(false, 5000u, 5500u, 300u, 2000u);
    assert(fast2000.events >= 385u);
    assert(fast2000.pairs >= 185u);
    assert(fast2000.min_final_lead_hus >= 3075u);

    sim_result_t fast800 = simulate(false, 5000u, 5500u, 300u, 800u);
    assert(fast800.events >= 385u);
    assert(fast800.pairs >= 190u);
    assert(fast800.bis2_copy[0] >= 180u);
    assert(fast800.min_final_lead_hus >= 3075u);

    sim_result_t acl50_tight = simulate(false, 4000u, 4500u, 50u, 1600u);
    sim_result_t acl50_rec = simulate(true, 4000u, 4500u, 50u, 1600u);
    sim_result_t acl50_chain = simulate_isr_chain(5000u, 5000u, 50u, 3600u);
    printf("alt4k   50    1600    %4u   %3u  %3u  %3u   %3u/%3u/%3u    %4u\n",
           acl50_tight.events, acl50_tight.bis1, acl50_tight.bis2, acl50_tight.pairs,
           acl50_tight.bis2_copy[0], acl50_tight.bis2_copy[1], acl50_tight.bis2_copy[2],
           acl50_tight.min_final_lead_hus);
    printf("rec4k   50    1600    %4u   %3u  %3u  %3u   %3u/%3u/%3u    %4u\n",
           acl50_rec.events, acl50_rec.bis1, acl50_rec.bis2, acl50_rec.pairs,
           acl50_rec.bis2_copy[0], acl50_rec.bis2_copy[1], acl50_rec.bis2_copy[2],
           acl50_rec.min_final_lead_hus);
    printf("chain   50    3600    %4u   %3u  %3u  %3u   %3u/%3u/%3u    %4u\n",
           acl50_chain.events, acl50_chain.bis1, acl50_chain.bis2, acl50_chain.pairs,
           acl50_chain.bis2_copy[0], acl50_chain.bis2_copy[1], acl50_chain.bis2_copy[2],
           acl50_chain.min_final_lead_hus);
    assert(acl50_tight.min_final_lead_hus >= 3075u);
    assert(acl50_rec.min_final_lead_hus >= 3075u);
    assert(acl50_chain.min_final_lead_hus >= 3075u);

    puts("mixed stream schedule: PASS");
    return 0;
}
