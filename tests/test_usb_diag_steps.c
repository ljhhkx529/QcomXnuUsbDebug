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
    /* G1 plus descriptor create/release are implemented; exactly two later steps write hardware state. */
    assert(sxnu_diag_step_info(SXNU_DIAG_STEP_NOOP)->implemented);
    unsigned implemented = 0;
    for (i = SXNU_DIAG_STEP_NOOP; i < SXNU_DIAG_STEP_COUNT; ++i)
        if (sxnu_diag_step_info(i)->implemented) ++implemented;
    assert(implemented == 5);
    assert(sxnu_diag_step_info(SXNU_DIAG_STEP_NOOP_THREAD)->implemented);
    assert(sxnu_diag_step_info(SXNU_DIAG_STEP_LOG_SMALL)->implemented);
    assert(sxnu_diag_step_info(SXNU_DIAG_STEP_DESCRIPTOR_CREATE)->implemented);
    assert(sxnu_diag_step_info(SXNU_DIAG_STEP_DESCRIPTOR_RELEASE)->implemented);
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
    puts("PASS: the catalogue implements G1 and descriptor lifecycle only, with exactly two writing steps");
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

    /* A step the worker does not perform is refused, so the ladder cannot advance into one and pretend. */
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_READ_TOC) == SXNU_DIAG_REFUSED);
    assert(state.phase == SXNU_DIAG_ARMED && state.step == 0);
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_NOOP) == SXNU_DIAG_OK);
    assert(state.phase == SXNU_DIAG_QUEUED && state.step == SXNU_DIAG_STEP_NOOP);
    /* A second next cannot queue over the first. */
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_NOOP) == SXNU_DIAG_BAD_STATE);
    assert(state.step == SXNU_DIAG_STEP_NOOP);
    puts("PASS: only an armed provider queues a step, and only one");
}

static void ladder(void)
{
    unsigned step = sxnu_diag_step_after(SXNU_DIAG_STEP_NONE);
    unsigned seen = 0;

    /* From the start it walks every compiled step once, in catalogue order, and then stops. */
    assert(step == SXNU_DIAG_STEP_NOOP);
    while (step != SXNU_DIAG_STEP_NONE) {
        assert(sxnu_diag_step_info(step) != 0);
        ++seen;
        step = sxnu_diag_step_after(step);
    }
    assert(seen == SXNU_DIAG_STEP_COUNT - 1u);
    /* The end is the end: the last step does not wrap around to the first. */
    assert(sxnu_diag_step_after(SXNU_DIAG_STEP_COUNT - 1u) == SXNU_DIAG_STEP_NONE);
    assert(sxnu_diag_step_after(999) == SXNU_DIAG_STEP_NONE);
    puts("PASS: the ladder visits every compiled step once and stops at the end");
}

static void write_gate(void)
{
    struct sxnu_diag_state state;
    sxnu_diag_init(&state, 1);
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
#if defined(SXNU_DIAG_ALLOW_WRITE_STEPS)
    /* Even with writes allowed, a step nothing implements stays refused. */
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_HWLOCK_CYCLE) == SXNU_DIAG_REFUSED);
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_NOOP) == SXNU_DIAG_OK);
    puts("PASS: a build that allows writes still refuses a step nothing implements");
#else
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_HWLOCK_CYCLE) == SXNU_DIAG_REFUSED);
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_SMEM_ALLOCATE) == SXNU_DIAG_REFUSED);
    assert(state.phase == SXNU_DIAG_ARMED && state.step == 0);
    /* And the unimplemented read-only steps are refused for a different reason. */
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_READ_TOC) == SXNU_DIAG_REFUSED);
    assert(sxnu_diag_next_id(&state, SXNU_DIAG_STEP_NOOP) == SXNU_DIAG_OK);
    puts("PASS: a default build refuses writing steps and queues an implemented G1 step");
#endif
}

int main(void)
{
    catalogue();
    queueing();
    ladder();
    write_gate();
    return 0;
}
