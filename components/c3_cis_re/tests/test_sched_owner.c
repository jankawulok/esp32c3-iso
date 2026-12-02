#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "c3_sched_owner.h"

typedef struct {
    bool prepare_fail;
    bool install_ok;
    bool store_attempted;
    bool retire_ok;
    bool restored_exact;
    bool fault;
    bool can_disable;
    unsigned prepare_calls;
    unsigned install_calls;
    unsigned retire_calls;
    unsigned can_disable_calls;
} mock_host_ctx_t;

static bool mock_prepare(c3_sched_owner_t *owner, const c3_sched_route_capture_t *baseline, void *ctx)
{
    mock_host_ctx_t *m = (mock_host_ctx_t *)ctx;
    m->prepare_calls++;
    assert(owner != NULL && baseline != NULL);
    if (m->prepare_fail) {
        return false;
    }
    owner->lifecycle_checked = true;
    owner->bindings_checked = true;
    owner->timers_checked = true;
    owner->program_controls_checked = true;
    owner->hook_preserved = true;
    owner->program_mapping = 0x3fcde000u;
    return true;
}

static bool mock_install(c3_sched_owner_t *owner, bool *out_store_attempted, void *ctx)
{
    mock_host_ctx_t *m = (mock_host_ctx_t *)ctx;
    m->install_calls++;
    *out_store_attempted = m->store_attempted;
    if (owner->config.profile == C3_SCHED_OWNER_PROFILE_PREFLIGHT_REFUSE) {
        *out_store_attempted = false;
        owner->refusal_stage = C3_ROUTE_BEFORE_STORE;
        return false;
    }
    if (!m->install_ok) {
        return false;
    }
    owner->engine.hs_owner.owner = C3_TIMER_COMPONENT;
    owner->engine.hs_owner.epoch = 2u;
    owner->engine.hus_owner.owner = C3_TIMER_COMPONENT;
    owner->engine.hus_owner.epoch = 2u;
    return true;
}

static bool mock_retire(c3_sched_owner_t *owner, c3_sched_owner_stats_t *stats, void *ctx)
{
    mock_host_ctx_t *m = (mock_host_ctx_t *)ctx;
    m->retire_calls++;
    if (!stats->adv_inserts && !stats->aux_adv_inserts &&
        !stats->scan_inserts && !stats->sync_inserts && !stats->con_inserts) {
        stats->adv_inserts = 32u;
        stats->aux_adv_inserts = 16u;
        stats->scan_inserts = 48u;
        stats->sync_inserts = 12u;
        stats->con_inserts = 261u;
    }
    stats->pushes = 293u;
    stats->starts = 293u;
    stats->finish_completed = 293u;
    stats->frame_returns = 293u;
    stats->runtime_passes = 586u;
    stats->retired = m->retire_ok;
    stats->restored_exact = m->restored_exact;
    stats->fault = m->fault;
    stats->hs_disabled = true;
    stats->hus_disabled = true;
    stats->queue_ok = true;
    if (m->retire_ok) {
        owner->engine.hs_owner.owner = C3_TIMER_NATIVE;
        owner->engine.hs_owner.epoch = 3u;
        owner->engine.hus_owner.owner = C3_TIMER_NATIVE;
        owner->engine.hus_owner.epoch = 3u;
        stats->can_disable = m->can_disable;
    }
    return m->retire_ok;
}

static bool mock_can_disable(c3_sched_owner_t *owner, void *ctx)
{
    (void)owner;
    mock_host_ctx_t *m = (mock_host_ctx_t *)ctx;
    m->can_disable_calls++;
    return m->can_disable;
}

static void make_baseline(c3_sched_route_capture_t *b)
{
    memset(b, 0, sizeof(*b));
    b->ip_table = 0x3fcd0000u;
    for (size_t i = 0; i < C3_SCHED_ROUTE_IMAGE_WORDS; ++i) {
        b->image.words[i] = 0x40000000u + (uint32_t)(i * 4u);
    }
}

static void test_config_validation(void)
{
    c3_sched_owner_config_t cfg;
    assert(!c3_sched_owner_config_valid(NULL));

    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_ACL_PERIPHERAL);
    assert(c3_sched_owner_config_valid(&cfg));
    assert(cfg.generation == 1u);
    assert(cfg.slice_rows == C3_SCHED_SLICE_ROWS);
    assert(cfg.slice_limit_hus == 22500u);
    assert(cfg.plan_step_budget == 64u);
    assert(cfg.allow_task_excluded);

    cfg.generation = 0u;
    assert(!c3_sched_owner_config_valid(&cfg));
    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_ACL_PERIPHERAL);

    cfg.slice_rows = 0u;
    assert(!c3_sched_owner_config_valid(&cfg));
    cfg.slice_rows = C3_SCHED_SLICE_ROWS + 1u;
    assert(!c3_sched_owner_config_valid(&cfg));
    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_ACL_PERIPHERAL);

    cfg.slice_limit_hus = 0u;
    assert(!c3_sched_owner_config_valid(&cfg));
    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_ACL_PERIPHERAL);

    cfg.plan_step_budget = 0u;
    assert(!c3_sched_owner_config_valid(&cfg));

    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_LE_AUDIO_CONTROL);
    assert(c3_sched_owner_config_valid(&cfg));
    assert(cfg.generation == 1u);
    assert(cfg.slice_rows == C3_SCHED_SLICE_ROWS);
    assert(cfg.slice_limit_hus == 22500u);
    assert(cfg.plan_step_budget == 64u);
    assert(cfg.allow_task_excluded);

    c3_sched_owner_config_default(&cfg, (c3_sched_owner_profile_t)99);
    assert(!c3_sched_owner_config_valid(&cfg));
}

static void test_acl_lifecycle_and_exclusion(void)
{
    c3_sched_owner_host_reset_active();

    c3_sched_route_capture_t baseline;
    make_baseline(&baseline);

    c3_sched_owner_t owner1 = {0}, owner2 = {0};
    c3_sched_owner_config_t cfg;
    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_ACL_PERIPHERAL);

    mock_host_ctx_t mock = {
        .install_ok = true,
        .store_attempted = true,
        .retire_ok = true,
        .restored_exact = true,
        .can_disable = true,
    };
    const c3_sched_owner_host_ops_t ops = {
        .ctx = &mock,
        .prepare = mock_prepare,
        .install = mock_install,
        .retire = mock_retire,
        .can_disable = mock_can_disable,
    };

    c3_sched_owner_stats_t stats = {0};
    assert(!c3_sched_owner_get_stats(&owner1, &stats));
    assert(!c3_sched_owner_install_host(&owner1, &ops));
    assert(!c3_sched_owner_retire_host(&owner1, &stats, &ops));

    assert(c3_sched_owner_prepare_host(&owner1, &baseline, &cfg, &ops));
    assert(owner1.state == C3_SCHED_OWNER_PREPARED);
    assert(!c3_sched_owner_retire_host(&owner1, &stats, &ops));

    /* Second simultaneous owner must be refused while owner1 holds active slot. */
    assert(!c3_sched_owner_prepare_host(&owner2, &baseline, &cfg, &ops));

    assert(c3_sched_owner_install_host(&owner1, &ops));
    assert(owner1.state == C3_SCHED_OWNER_INSTALLED);
    assert(owner1.window_active);
    assert(owner1.live_table_verified);
    assert(!c3_sched_owner_install_host(&owner1, &ops));
    assert(!c3_sched_owner_can_disable_host(&owner1, &ops));

    assert(c3_sched_owner_get_stats(&owner1, &stats));
    assert(stats.state == C3_SCHED_OWNER_INSTALLED);
    assert(stats.hs_owner == C3_TIMER_COMPONENT && stats.hs_epoch == 2u);

    assert(c3_sched_owner_retire_host(&owner1, &stats, &ops));
    assert(owner1.state == C3_SCHED_OWNER_RETIRED);
    assert(!owner1.window_active);
    assert(stats.retired && stats.restored_exact && !stats.fault);
    assert(stats.adv_inserts == 32u && stats.con_inserts == 261u);
    assert(stats.pushes == 293u && stats.runtime_passes == 586u);
    assert(stats.hs_owner == C3_TIMER_NATIVE && stats.hs_epoch == 3u);
    assert(c3_sched_owner_can_disable_host(&owner1, &ops));

    /* Cannot retire twice, and now owner2 can cleanly acquire ownership. */
    assert(!c3_sched_owner_retire_host(&owner1, &stats, &ops));
    assert(c3_sched_owner_prepare_host(&owner2, &baseline, &cfg, &ops));
    assert(c3_sched_owner_install_host(&owner2, &ops));
    assert(c3_sched_owner_retire_host(&owner2, &stats, &ops));
}

static void test_preflight_refusal_releases_lock(void)
{
    c3_sched_owner_host_reset_active();

    c3_sched_route_capture_t baseline;
    make_baseline(&baseline);

    c3_sched_owner_t owner = {0};
    c3_sched_owner_config_t cfg;
    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_PREFLIGHT_REFUSE);

    mock_host_ctx_t mock = {.install_ok = true};
    const c3_sched_owner_host_ops_t ops = {
        .ctx = &mock,
        .prepare = mock_prepare,
        .install = mock_install,
        .retire = mock_retire,
        .can_disable = mock_can_disable,
    };

    assert(c3_sched_owner_prepare_host(&owner, &baseline, &cfg, &ops));
    assert(!c3_sched_owner_install_host(&owner, &ops));
    assert(owner.state == C3_SCHED_OWNER_UNINIT);
    assert(!owner.installer.store_attempted);
    assert(owner.refusal_stage == C3_ROUTE_BEFORE_STORE);

    /* Because pre-store refusal made zero stores, another prepare is allowed. */
    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_CUSTOM);
    mock.store_attempted = true;
    assert(c3_sched_owner_prepare_host(&owner, &baseline, &cfg, &ops));
    assert(c3_sched_owner_install_host(&owner, &ops));
    mock.retire_ok = true;
    mock.restored_exact = true;
    mock.can_disable = true;
    c3_sched_owner_stats_t stats = {0};
    assert(c3_sched_owner_retire_host(&owner, &stats, &ops));
}

static void test_post_store_fault_latches_fail_closed(void)
{
    c3_sched_owner_host_reset_active();

    c3_sched_route_capture_t baseline;
    make_baseline(&baseline);

    c3_sched_owner_t owner1 = {0}, owner2 = {0};
    c3_sched_owner_config_t cfg;
    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_CUSTOM);

    mock_host_ctx_t mock = {
        .install_ok = false,
        .store_attempted = true,
    };
    const c3_sched_owner_host_ops_t ops = {
        .ctx = &mock,
        .prepare = mock_prepare,
        .install = mock_install,
        .retire = mock_retire,
        .can_disable = mock_can_disable,
    };

    assert(c3_sched_owner_prepare_host(&owner1, &baseline, &cfg, &ops));
    assert(!c3_sched_owner_install_host(&owner1, &ops));
    assert(owner1.state == C3_SCHED_OWNER_FAULT);

    /* Fail-closed: cannot re-prepare owner1, cannot take over with owner2, cannot disable. */
    mock.install_ok = true;
    assert(!c3_sched_owner_prepare_host(&owner1, &baseline, &cfg, &ops));
    assert(!c3_sched_owner_prepare_host(&owner2, &baseline, &cfg, &ops));
    assert(!c3_sched_owner_can_disable_host(&owner1, &ops));

    /* Also verify retire failure latches FAULT and keeps lock. */
    c3_sched_owner_host_reset_active();
    memset(&owner1, 0, sizeof(owner1));
    mock.retire_ok = false;
    mock.restored_exact = false;
    assert(c3_sched_owner_prepare_host(&owner1, &baseline, &cfg, &ops));
    assert(c3_sched_owner_install_host(&owner1, &ops));
    c3_sched_owner_stats_t stats = {0};
    assert(!c3_sched_owner_retire_host(&owner1, &stats, &ops));
    assert(owner1.state == C3_SCHED_OWNER_FAULT);
    assert(stats.fault);
    assert(!c3_sched_owner_prepare_host(&owner2, &baseline, &cfg, &ops));
}

static void test_le_audio_control_profile_lifecycle(void)
{
    c3_sched_owner_host_reset_active();

    c3_sched_route_capture_t baseline;
    make_baseline(&baseline);

    c3_sched_owner_t owner = {0};
    c3_sched_owner_config_t cfg;
    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_LE_AUDIO_CONTROL);

    mock_host_ctx_t mock = {
        .install_ok = true,
        .store_attempted = true,
        .retire_ok = true,
        .restored_exact = true,
        .can_disable = true,
    };
    const c3_sched_owner_host_ops_t ops = {
        .ctx = &mock,
        .prepare = mock_prepare,
        .install = mock_install,
        .retire = mock_retire,
        .can_disable = mock_can_disable,
    };

    assert(c3_sched_owner_prepare_host(&owner, &baseline, &cfg, &ops));
    assert(c3_sched_owner_install_host(&owner, &ops));

    /* Verify live LE Audio counters propagate from owner fields to get_stats() and retire(). */
    owner.adv_inserts = 11u;
    owner.aux_adv_inserts = 22u;
    owner.scan_inserts = 33u;
    owner.sync_inserts = 44u;
    owner.con_inserts = 55u;

    c3_sched_owner_stats_t stats = {0};
    assert(c3_sched_owner_get_stats(&owner, &stats));
    assert(stats.adv_inserts == 11u && stats.aux_adv_inserts == 22u &&
           stats.scan_inserts == 33u && stats.sync_inserts == 44u &&
           stats.con_inserts == 55u);

    assert(c3_sched_owner_retire_host(&owner, &stats, &ops));
    assert(owner.state == C3_SCHED_OWNER_RETIRED);
    assert(stats.adv_inserts == 11u && stats.aux_adv_inserts == 22u &&
           stats.scan_inserts == 33u && stats.sync_inserts == 44u &&
           stats.con_inserts == 55u);
    assert(c3_sched_owner_can_disable_host(&owner, &ops));
}

static bool mock_bis_is_node(uintptr_t node, uint32_t start_cbk, uint32_t cancel_cbk)
{
    return node != 0u && start_cbk != 0u && cancel_cbk != 0u;
}

static bool mock_bis_is_ctrl(uintptr_t node, uint32_t start_cbk, uint32_t cancel_cbk)
{
    return node != 0u && start_cbk == 1u && cancel_cbk == 1u;
}

static bool mock_bis_verify_cb(uintptr_t node, uint32_t target, bool is_cancel)
{
    (void)is_cancel;
    return node != 0u && target != 0u;
}

static bool mock_bis_verify_frame(uint32_t target, uint32_t token)
{
    return target != 0u && token >= 16u;
}

static unsigned mock_finish_begin(void *ctx, c3_sched_finish_kind_t kind)
{
    (void)ctx;
    return kind == C3_FINISH_END ? 1u : 0u;
}

static void mock_finish_end(void *ctx, c3_sched_finish_kind_t kind,
                            unsigned token, c3_sched_finish_result_t result)
{
    (void)ctx;
    (void)kind;
    (void)token;
    (void)result;
}

static void test_le_audio_bis_profile_validation_and_lifecycle(void)
{
    c3_sched_owner_host_reset_active();

    c3_sched_route_capture_t baseline;
    make_baseline(&baseline);

    c3_sched_owner_config_t cfg;
    c3_sched_owner_config_default(&cfg, C3_SCHED_OWNER_PROFILE_LE_AUDIO_BIS);
    /* Missing required BIS hooks must fail validation. */
    assert(!c3_sched_owner_config_valid(&cfg));

    cfg.bis.is_node = mock_bis_is_node;
    assert(!c3_sched_owner_config_valid(&cfg));
    cfg.bis.verify_callback = mock_bis_verify_cb;
    assert(!c3_sched_owner_config_valid(&cfg));
    cfg.bis.verify_frame = mock_bis_verify_frame;
    cfg.bis.is_control_node = mock_bis_is_ctrl;
    assert(c3_sched_owner_config_valid(&cfg));

    /* Unpaired finish hooks must fail validation. */
    cfg.finish.begin = mock_finish_begin;
    assert(!c3_sched_owner_config_valid(&cfg));
    cfg.finish.end = mock_finish_end;
    assert(c3_sched_owner_config_valid(&cfg));
    cfg.finish.begin = NULL;
    assert(!c3_sched_owner_config_valid(&cfg));
    cfg.finish.begin = mock_finish_begin;
    assert(c3_sched_owner_config_valid(&cfg));

    c3_sched_owner_t owner = {0};
    mock_host_ctx_t mock = {
        .install_ok = true,
        .store_attempted = true,
        .retire_ok = true,
        .restored_exact = true,
        .can_disable = true,
    };
    const c3_sched_owner_host_ops_t ops = {
        .ctx = &mock,
        .prepare = mock_prepare,
        .install = mock_install,
        .retire = mock_retire,
        .can_disable = mock_can_disable,
    };

    assert(c3_sched_owner_prepare_host(&owner, &baseline, &cfg, &ops));
    assert(c3_sched_owner_install_host(&owner, &ops));

    owner.adv_inserts = 4u;
    owner.aux_adv_inserts = 5u;
    owner.scan_inserts = 6u;
    owner.sync_inserts = 7u;
    owner.con_inserts = 8u;
    owner.bis_inserts = 9u;

    c3_sched_owner_stats_t stats = {0};
    assert(c3_sched_owner_get_stats(&owner, &stats));
    assert(stats.adv_inserts == 4u && stats.aux_adv_inserts == 5u &&
           stats.scan_inserts == 6u && stats.sync_inserts == 7u &&
           stats.con_inserts == 8u && stats.bis_inserts == 9u);

    assert(c3_sched_owner_retire_host(&owner, &stats, &ops));
    assert(owner.state == C3_SCHED_OWNER_RETIRED);
    assert(stats.adv_inserts == 4u && stats.aux_adv_inserts == 5u &&
           stats.scan_inserts == 6u && stats.sync_inserts == 7u &&
           stats.con_inserts == 8u && stats.bis_inserts == 9u);
    assert(c3_sched_owner_can_disable_host(&owner, &ops));
}

int main(void)
{
    test_config_validation();
    test_acl_lifecycle_and_exclusion();
    test_preflight_refusal_releases_lock();
    test_post_store_fault_latches_fail_closed();
    test_le_audio_control_profile_lifecycle();
    test_le_audio_bis_profile_validation_and_lifecycle();
    printf("test_sched_owner PASS\n");
    return 0;
}
