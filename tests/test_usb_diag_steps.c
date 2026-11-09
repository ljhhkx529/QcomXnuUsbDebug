/* SPDX-License-Identifier: MIT */
/* The compiled step catalogue, checked from both sides of its build-time gate.
 *
 * Same test binary, two builds: without SXNU_DIAG_ALLOW_WRITE_STEPS the writing steps must be refused, and with it they
 * must be accepted. Compiling it twice is what makes "the gate is a build-time decision" a fact rather than a comment. */
#include "kernel/QcomUsbDiagSteps.h"
#include <assert.h>
#include <stdio.h>

static void catalogue(void)
{
    const char *names[SXNU_DIAG_STEP_COUNT] = {0};
    unsigned i, j, writes = 0;

    for (i = SXNU_DIAG_STEP_NOOP; i < SXNU_DIAG_STEP_COUNT; ++i) {
        const struct sxnu_diag_step *step = sxnu_diag_step_info(i);
        assert(step && step->name && step->name[0]);
        for (j = 0; j < i; ++j) assert(names[j] != step->name);
        names[i] = step->name;
        if (step->writes) ++writes;
    }
    assert(sxnu_diag_step_info(SXNU_DIAG_STEP_NONE) == 0);
    assert(sxnu_diag_step_info(SXNU_DIAG_STEP_COUNT) == 0);
    assert(sxnu_diag_step_info(999) == 0);
    /* Exactly two steps write, and both are the ones a reviewer has to approve. */
    assert(writes == 2);
    assert(sxnu_diag_step_info(SXNU_DIAG_STEP_HWLOCK_CYCLE)->writes);
    assert(sxnu_diag_step_info(SXNU_DIAG_STEP_SMEM_ALLOCATE)->writes);
    /* The read-only ladder never writes. */
    assert(!sxnu_diag_step_info(SXNU_DIAG_STEP_READ_TOC)->writes);
    assert(!sxnu_diag_step_info(SXNU_DIAG_STEP_READ_PARTITION)->writes);
    assert(!sxnu_diag_step_info(SXNU_DIAG_STEP_READ_ITEM)->writes);
    assert(!sxnu_diag_step_info(SXNU_DIAG_STEP_UNMAP)->writes);
    assert(!sxnu_diag_step_info(SXNU_DIAG_STEP_HWLOCK_IDENTIFY)->writes);
    /* And the flags say what each step touches. */
    assert(sxnu_diag_step_info(SXNU_DIAG_STEP_READ_TOC)->touches_smem);
    assert(sxnu_diag_step_info(SXNU_DIAG_STEP_HWLOCK_IDENTIFY)->touches_mmio);
    assert(!sxnu_diag_step_info(SXNU_DIAG_STEP_NOOP)->touches_smem);
    puts("PASS: the catalogue is contiguous, unique, and marks exactly two writing steps");
}

static void queueing(void)
{
    struct sxnu_diag_state state;

    sxnu_diag_init(&state, 1);
    /* A step cannot be queued before ARM. */
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_NOOP) == SXNU_DIAG_BAD_STATE);
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_NONE) == SXNU_DIAG_BAD_STATE);
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_COUNT) == SXNU_DIAG_BAD_STATE);
    assert(state.phase == SXNU_DIAG_ARMED && state.step == 0);

    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_READ_TOC) == SXNU_DIAG_OK);
    assert(state.phase == SXNU_DIAG_QUEUED && state.step == SXNU_DIAG_STEP_READ_TOC);
    /* A second next cannot queue over the first. */
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_READ_ITEM) == SXNU_DIAG_BAD_STATE);
    assert(state.step == SXNU_DIAG_STEP_READ_TOC);
    puts("PASS: only an armed provider queues a step, and only one");
}

static void write_gate(void)
{
    struct sxnu_diag_state state;
    sxnu_diag_init(&state, 1);
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
#if defined(SXNU_DIAG_ALLOW_WRITE_STEPS)
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_HWLOCK_CYCLE) == SXNU_DIAG_OK);
    puts("PASS: a build that allows writes accepts the writing step");
#else
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_HWLOCK_CYCLE) == SXNU_DIAG_REFUSED);
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_SMEM_ALLOCATE) == SXNU_DIAG_REFUSED);
    assert(state.phase == SXNU_DIAG_ARMED && state.step == 0);
    /* The read-only ladder still works in a build that cannot write. */
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_READ_TOC) == SXNU_DIAG_OK);
    puts("PASS: a default build refuses the writing step and still queues the read-only ones");
#endif
}

int main(void)
{
    catalogue();
    queueing();
    write_gate();
    return 0;
}
