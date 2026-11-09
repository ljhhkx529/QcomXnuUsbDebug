/* SPDX-License-Identifier: MIT */
#include "kernel/QcomUsbDiagnostic.h"
#include <assert.h>
#include <stdio.h>

static void test_lifecycle(void)
{
    struct sxnu_diag_state state, before;

    sxnu_diag_init(&state, 0);
    assert(state.phase == SXNU_DIAG_DISABLED);
    before = state;
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_BAD_STATE);
    assert(state.phase == before.phase && state.generation == before.generation);

    sxnu_diag_init(&state, 1);
    assert(state.phase == SXNU_DIAG_IDLE && state.generation == 0 && state.step == 0);
    assert(sxnu_diag_next(&state) == SXNU_DIAG_BAD_STATE);
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
    assert(state.phase == SXNU_DIAG_ARMED && state.generation == 1 && state.step == 0);
    before = state;
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_BAD_STATE);
    assert(state.phase == before.phase && state.generation == before.generation);
    assert(sxnu_diag_cancel(&state) == SXNU_DIAG_OK);
    assert(state.phase == SXNU_DIAG_IDLE && state.last_rc == SXNU_DIAG_CANCELLED);

    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK && state.generation == 2);
    assert(sxnu_diag_next(&state) == SXNU_DIAG_OK);
    assert(state.phase == SXNU_DIAG_QUEUED && state.step == 1);
    assert(sxnu_diag_begin(&state) == SXNU_DIAG_OK && state.phase == SXNU_DIAG_RUNNING);
    assert(sxnu_diag_cancel(&state) == SXNU_DIAG_BAD_STATE);
    assert(sxnu_diag_complete(&state, SXNU_DIAG_OK) == SXNU_DIAG_OK);
    assert(state.phase == SXNU_DIAG_DONE && state.last_rc == 0);
    assert(sxnu_diag_complete(&state, -9) == SXNU_DIAG_BAD_STATE);
    assert(sxnu_diag_reset(&state) == SXNU_DIAG_OK && state.phase == SXNU_DIAG_IDLE);

    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK && state.generation == 3);
    assert(sxnu_diag_next(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_begin(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_complete(&state, -9) == SXNU_DIAG_OK);
    assert(state.phase == SXNU_DIAG_FAILED && state.last_rc == -9);
    assert(sxnu_diag_reset(&state) == SXNU_DIAG_OK);
    puts("PASS: diagnostic lifecycle accepts only legal single-step transitions");
}

static void test_disconnect_and_generation(void)
{
    struct sxnu_diag_state state;

    sxnu_diag_init(&state, 1);
    state.generation = UINT32_MAX;
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK && state.generation == 1);
    sxnu_diag_disconnect(&state);
    assert(state.phase == SXNU_DIAG_IDLE && state.step == 0 &&
           state.last_rc == SXNU_DIAG_DISCONNECTED);

    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_next(&state) == SXNU_DIAG_OK);
    sxnu_diag_disconnect(&state);
    assert(state.phase == SXNU_DIAG_IDLE && state.last_rc == SXNU_DIAG_DISCONNECTED);

    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_next(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_begin(&state) == SXNU_DIAG_OK);
    sxnu_diag_disconnect(&state);
    assert(state.phase == SXNU_DIAG_FAILED && state.last_rc == SXNU_DIAG_DISCONNECTED);
    sxnu_diag_disconnect(&state);
    assert(state.phase == SXNU_DIAG_FAILED);
    assert(sxnu_diag_reset(&state) == SXNU_DIAG_OK);

    assert(sxnu_diag_phase_name(SXNU_DIAG_DISABLED)[0] == 'd');
    assert(sxnu_diag_phase_name(SXNU_DIAG_IDLE)[0] == 'i');
    assert(sxnu_diag_phase_name((enum sxnu_diag_phase)99)[0] == 'i');
    puts("PASS: disconnect is bounded and generation never wraps to zero");
}

static void test_single_owner_and_deadline(void)
{
    struct sxnu_diag_state state;
    struct sxnu_diag_ticket ticket, duplicate, stale;

    sxnu_diag_init(&state, 1);
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_next(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_claim(&state, 100, 25, &ticket) == SXNU_DIAG_OK);
    assert(ticket.generation == 1 && ticket.step == 1 && ticket.deadline == 125);
    duplicate = ticket;
    assert(sxnu_diag_claim(&state, 101, 25, &duplicate) == SXNU_DIAG_BAD_STATE);
    assert(sxnu_diag_finish(&state, &ticket, SXNU_DIAG_OK, 124) == SXNU_DIAG_OK);
    assert(state.phase == SXNU_DIAG_DONE);
    assert(sxnu_diag_finish(&state, &ticket, SXNU_DIAG_OK, 124) == SXNU_DIAG_STALE);
    assert(sxnu_diag_reset(&state) == SXNU_DIAG_OK);

    /* A result from generation 1 cannot finish generation 2. */
    stale = ticket;
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_next(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_claim(&state, 200, 25, &ticket) == SXNU_DIAG_OK);
    assert(sxnu_diag_finish(&state, &stale, SXNU_DIAG_OK, 201) == SXNU_DIAG_STALE);
    assert(state.phase == SXNU_DIAG_RUNNING);

    /* Boundary completion is a timeout; late success cannot overwrite it. */
    assert(sxnu_diag_finish(&state, &ticket, SXNU_DIAG_OK, 225) == SXNU_DIAG_TIMEOUT);
    assert(state.phase == SXNU_DIAG_FAILED && state.last_rc == SXNU_DIAG_TIMEOUT);
    assert(sxnu_diag_finish(&state, &ticket, SXNU_DIAG_OK, 226) == SXNU_DIAG_STALE);
    assert(sxnu_diag_reset(&state) == SXNU_DIAG_OK);

    /* Saturation prevents a wrapping deadline from expiring immediately. */
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_next(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_claim(&state, UINT64_MAX - 2, 10, &ticket) == SXNU_DIAG_OK);
    assert(ticket.deadline == UINT64_MAX);
    assert(sxnu_diag_expire(&state, &ticket, UINT64_MAX - 1) == SXNU_DIAG_OK);
    assert(sxnu_diag_expire(&state, &ticket, UINT64_MAX) == SXNU_DIAG_TIMEOUT);
    puts("PASS: one ticket owns the worker and deadline/late completion are bounded");
}


/* H3: two requests and a status flood leave exactly one owner, and nothing that
 * was refused can ever be completed later. */
static void test_h3_single_owner_under_contention(void)
{
    struct sxnu_diag_state state, snapshot;
    struct sxnu_diag_ticket first, second, stale;
    int i;

    sxnu_diag_init(&state, 1);
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
    /* Two NEXT commands: the second cannot queue a second step. */
    assert(sxnu_diag_next(&state) == SXNU_DIAG_OK && state.step == 1);
    assert(sxnu_diag_next(&state) == SXNU_DIAG_BAD_STATE && state.step == 1);
    assert(state.phase == SXNU_DIAG_QUEUED);

    /* Two claims: exactly one owns the worker, and the loser's ticket is inert. */
    assert(sxnu_diag_claim(&state, 10, 25, &first) == SXNU_DIAG_OK);
    second = first;
    assert(sxnu_diag_claim(&state, 11, 25, &second) == SXNU_DIAG_BAD_STATE);
    assert(state.phase == SXNU_DIAG_RUNNING);
    /* RESET cannot tidy up work that is in flight. */
    assert(sxnu_diag_reset(&state) == SXNU_DIAG_BAD_STATE);
    assert(state.phase == SXNU_DIAG_RUNNING);
    /* The owner completes the step once; a copy of its ticket cannot do it again. */
    assert(sxnu_diag_finish(&state, &first, SXNU_DIAG_OK, 12) == SXNU_DIAG_OK);
    assert(sxnu_diag_finish(&state, &second, SXNU_DIAG_OK, 13) == SXNU_DIAG_STALE);

    /* A flood of status reads changes nothing. */
    snapshot = state;
    for (i = 0; i < 1000; ++i) (void)sxnu_diag_phase_name(state.phase);
    assert(state.phase == snapshot.phase && state.step == snapshot.step &&
           state.generation == snapshot.generation && state.last_rc == snapshot.last_rc);

    /* After the completed step, reset is legal and a spent ticket stays inert. */
    assert(sxnu_diag_finish(&state, &first, SXNU_DIAG_OK, 20) == SXNU_DIAG_STALE);
    assert(state.phase == SXNU_DIAG_DONE);
    assert(sxnu_diag_reset(&state) == SXNU_DIAG_OK && state.phase == SXNU_DIAG_IDLE);
    assert(sxnu_diag_finish(&state, &first, SXNU_DIAG_OK, 21) == SXNU_DIAG_STALE);

    /* NEXT then CANCEL: the queued step is dropped and cannot be claimed afterwards. */
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_next(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_cancel(&state) == SXNU_DIAG_OK);
    assert(state.phase == SXNU_DIAG_IDLE && state.step == 0 && state.last_rc == SXNU_DIAG_CANCELLED);
    stale = first;
    assert(sxnu_diag_claim(&state, 30, 25, &stale) == SXNU_DIAG_BAD_STATE);

    /* A ticket from an older generation cannot finish the new step. */
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_next(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_claim(&state, 40, 25, &first) == SXNU_DIAG_OK);
    stale = first;
    stale.generation = first.generation - 1u;
    assert(sxnu_diag_finish(&state, &stale, SXNU_DIAG_OK, 41) == SXNU_DIAG_STALE);
    assert(state.phase == SXNU_DIAG_RUNNING);
    puts("PASS: H3 two next/claim attempts leave one owner and a status flood changes nothing");
}

/* H4: every step has a deadline, expiry is terminal, and a late worker cannot
 * turn a timeout into success. */
static void test_h4_deadline_bounds(void)
{
    struct sxnu_diag_state state;
    struct sxnu_diag_ticket ticket;

    sxnu_diag_init(&state, 1);
    /* No unbounded step: a zero budget is refused and the step stays queued. */
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_next(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_claim(&state, 5, 0, &ticket) == SXNU_DIAG_BAD_STATE);
    assert(state.phase == SXNU_DIAG_QUEUED);

    assert(sxnu_diag_claim(&state, 100, 25, &ticket) == SXNU_DIAG_OK);
    assert(ticket.deadline == 125);
    /* One tick before the deadline the step still runs. */
    assert(sxnu_diag_expire(&state, &ticket, 124) == SXNU_DIAG_OK);
    assert(state.phase == SXNU_DIAG_RUNNING);
    /* At the deadline it has timed out, and the state can still be audited. */
    assert(sxnu_diag_expire(&state, &ticket, 125) == SXNU_DIAG_TIMEOUT);
    assert(state.phase == SXNU_DIAG_FAILED && state.last_rc == SXNU_DIAG_TIMEOUT);
    assert(state.step == 1 && state.generation == 1);
    /* A worker that finishes late cannot undo it. */
    assert(sxnu_diag_finish(&state, &ticket, SXNU_DIAG_OK, 126) == SXNU_DIAG_STALE);
    assert(state.phase == SXNU_DIAG_FAILED && state.last_rc == SXNU_DIAG_TIMEOUT);
    /* Recovery is explicit, and the next arm is a new generation. */
    assert(sxnu_diag_reset(&state) == SXNU_DIAG_OK && state.phase == SXNU_DIAG_IDLE);
    assert(sxnu_diag_arm(&state) == SXNU_DIAG_OK && state.generation == 2);

    /* A worker that never completes: the deadline alone ends it, once. */
    assert(sxnu_diag_next(&state) == SXNU_DIAG_OK);
    assert(sxnu_diag_claim(&state, 200, 10, &ticket) == SXNU_DIAG_OK);
    assert(sxnu_diag_expire(&state, &ticket, 209) == SXNU_DIAG_OK);
    assert(sxnu_diag_expire(&state, &ticket, 210) == SXNU_DIAG_TIMEOUT);
    assert(sxnu_diag_expire(&state, &ticket, 211) == SXNU_DIAG_STALE);
    puts("PASS: H4 deadline expiry is bounded, auditable and cannot be undone by a late worker");
}

int main(void)
{
    test_lifecycle();
    test_disconnect_and_generation();
    test_single_owner_and_deadline();
    test_h3_single_owner_under_contention();
    test_h4_deadline_bounds();
    return 0;
}
