/* SPDX-License-Identifier: MIT */
#include "kernel/QcomUsbDiagSteps.h"

static const struct sxnu_diag_step kSteps[SXNU_DIAG_STEP_COUNT] = {
    [SXNU_DIAG_STEP_NONE] = {"none", 0, 0, 0, 0},
    [SXNU_DIAG_STEP_NOOP] = {"noop", 0, 0, 0, 1},
    [SXNU_DIAG_STEP_NOOP_THREAD] = {"noop-thread", 0, 0, 0, 1},
    [SXNU_DIAG_STEP_LOG_SMALL] = {"log-small", 0, 0, 0, 1},
    [SXNU_DIAG_STEP_DESCRIPTOR_CREATE] = {"descriptor-create", 1, 0, 0, 1},
    [SXNU_DIAG_STEP_DESCRIPTOR_RELEASE] = {"descriptor-release", 0, 0, 0, 1},
    [SXNU_DIAG_STEP_MAP_CREATE] = {"map-create", 1, 0, 0, 0},
    [SXNU_DIAG_STEP_READ_TOC] = {"read-toc", 1, 0, 0, 0},
    [SXNU_DIAG_STEP_READ_PARTITION] = {"read-partition", 1, 0, 0, 0},
    [SXNU_DIAG_STEP_READ_ITEM] = {"read-item", 1, 0, 0, 0},
    [SXNU_DIAG_STEP_UNMAP] = {"unmap", 1, 0, 0, 0},
    [SXNU_DIAG_STEP_HWLOCK_IDENTIFY] = {"hwlock-identify", 0, 1, 0, 0},
    [SXNU_DIAG_STEP_HWLOCK_CYCLE] = {"hwlock-cycle", 0, 1, 1, 0},
    [SXNU_DIAG_STEP_SMEM_ALLOCATE] = {"smem-allocate", 1, 0, 1, 0},
};

const struct sxnu_diag_step *sxnu_diag_step_info(unsigned id)
{
    if (id == SXNU_DIAG_STEP_NONE || id >= SXNU_DIAG_STEP_COUNT) return 0;
    return &kSteps[id];
}

int sxnu_diag_next_id(struct sxnu_diag_state *state, unsigned id)
{
    const struct sxnu_diag_step *step = sxnu_diag_step_info(id);
    if (!state || !step) return SXNU_DIAG_BAD_STATE;
    /* A step the worker cannot perform is refused rather than queued: the provider must never report success for work it
     * did not do, and a ladder that advanced into one would be exactly that. */
    if (!step->implemented) return SXNU_DIAG_REFUSED;
#if !defined(SXNU_DIAG_ALLOW_WRITE_STEPS)
    /* A default build carries the catalogue but cannot run the steps that write: the gate is a compile-time decision,
     * not a runtime request the host could talk its way past. */
    if (step->writes) return SXNU_DIAG_REFUSED;
#endif
    if (state->phase != SXNU_DIAG_ARMED) return SXNU_DIAG_BAD_STATE;
    state->step = id;
    state->last_rc = SXNU_DIAG_OK;
    state->phase = SXNU_DIAG_QUEUED;
    return SXNU_DIAG_OK;
}

unsigned sxnu_diag_step_after(unsigned completed)
{
    /* Linear on purpose: the ladder is the runbook's order, and a host that cannot name a step cannot skip one. */
    if (completed == SXNU_DIAG_STEP_NONE) return SXNU_DIAG_STEP_NOOP;
    if (completed >= SXNU_DIAG_STEP_COUNT - 1u) return SXNU_DIAG_STEP_NONE;
    return completed + 1u;
}
