/* SPDX-License-Identifier: MIT
 * Pure, allocation-free state machine for a single bounded diagnostic step.
 * It performs no I/O and is shared by the kernel transport and host tests.
 */
#ifndef QCOM_USB_DIAGNOSTIC_H
#define QCOM_USB_DIAGNOSTIC_H

#include <stdint.h>

enum sxnu_diag_phase {
    SXNU_DIAG_DISABLED = 0,
    SXNU_DIAG_IDLE,
    SXNU_DIAG_ARMED,
    SXNU_DIAG_QUEUED,
    SXNU_DIAG_RUNNING,
    SXNU_DIAG_DONE,
    SXNU_DIAG_FAILED
};

enum sxnu_diag_result {
    SXNU_DIAG_OK = 0,
    SXNU_DIAG_BAD_STATE = -1,
    SXNU_DIAG_CANCELLED = -2,
    SXNU_DIAG_DISCONNECTED = -3,
    SXNU_DIAG_TIMEOUT = -4,
    SXNU_DIAG_STALE = -5,
    SXNU_DIAG_REFUSED = -6,  /* the step exists but this build does not allow it */
    SXNU_DIAG_BACKPRESSURE = -7 /* a bounded diagnostic record was not accepted whole */
};

struct sxnu_diag_state {
    enum sxnu_diag_phase phase;
    uint32_t generation;
    uint32_t step;
    uint32_t ticket_id;   /* monotonic: a ticket is valid for exactly one use */
    int32_t last_rc;
};

/* Immutable ownership token handed to exactly one normal worker.  The USB
 * service remains the only writer of sxnu_diag_state; a worker returns this
 * token and a result instead of touching shared protocol state. */
struct sxnu_diag_ticket {
    uint32_t generation;
    uint32_t step;
    uint32_t id;           /* matches the state's ticket_id only while this ticket may still act */
    uint64_t deadline;
};

static inline const char *
sxnu_diag_phase_name(enum sxnu_diag_phase phase)
{
    switch (phase) {
    case SXNU_DIAG_DISABLED: return "disabled";
    case SXNU_DIAG_IDLE: return "idle";
    case SXNU_DIAG_ARMED: return "armed";
    case SXNU_DIAG_QUEUED: return "queued";
    case SXNU_DIAG_RUNNING: return "running";
    case SXNU_DIAG_DONE: return "done";
    case SXNU_DIAG_FAILED: return "failed";
    default: return "invalid";
    }
}

static inline void
sxnu_diag_init(struct sxnu_diag_state *state, int enabled)
{
    if (!state) return;
    state->phase = enabled ? SXNU_DIAG_IDLE : SXNU_DIAG_DISABLED;
    state->generation = 0;
    state->step = 0;
    state->ticket_id = 0;
    state->last_rc = SXNU_DIAG_OK;
}

static inline int
sxnu_diag_arm(struct sxnu_diag_state *state)
{
    if (!state || state->phase != SXNU_DIAG_IDLE) return SXNU_DIAG_BAD_STATE;
    state->generation = state->generation == UINT32_MAX ? 1u : state->generation + 1u;
    state->step = 0;
    state->last_rc = SXNU_DIAG_OK;
    state->phase = SXNU_DIAG_ARMED;
    return SXNU_DIAG_OK;
}

static inline int
sxnu_diag_next(struct sxnu_diag_state *state)
{
    if (!state || state->phase != SXNU_DIAG_ARMED) return SXNU_DIAG_BAD_STATE;
    state->step = 1u; /* H1/H2 expose exactly one compiled-in NOOP step. */
    state->last_rc = SXNU_DIAG_OK;
    state->phase = SXNU_DIAG_QUEUED;
    return SXNU_DIAG_OK;
}

static inline int
sxnu_diag_begin(struct sxnu_diag_state *state)
{
    if (!state || state->phase != SXNU_DIAG_QUEUED) return SXNU_DIAG_BAD_STATE;
    state->phase = SXNU_DIAG_RUNNING;
    return SXNU_DIAG_OK;
}

static inline int
sxnu_diag_claim(struct sxnu_diag_state *state, uint64_t now, uint64_t budget,
                struct sxnu_diag_ticket *ticket)
{
    if (!state || !ticket || !budget || state->phase != SXNU_DIAG_QUEUED)
        return SXNU_DIAG_BAD_STATE;
    ticket->generation = state->generation;
    ticket->step = state->step;
    ticket->id = ++state->ticket_id;
    ticket->deadline = UINT64_MAX - now < budget ? UINT64_MAX : now + budget;
    state->phase = SXNU_DIAG_RUNNING;
    return SXNU_DIAG_OK;
}

static inline int
sxnu_diag_ticket_current(const struct sxnu_diag_state *state,
                         const struct sxnu_diag_ticket *ticket)
{
    return state && ticket && state->phase == SXNU_DIAG_RUNNING &&
           state->generation == ticket->generation && state->step == ticket->step &&
           state->ticket_id == ticket->id;
}

static inline int
sxnu_diag_expire(struct sxnu_diag_state *state,
                 const struct sxnu_diag_ticket *ticket, uint64_t now)
{
    if (!sxnu_diag_ticket_current(state, ticket)) return SXNU_DIAG_STALE;
    if (now < ticket->deadline) return SXNU_DIAG_OK;
    /* The step is over: its ticket cannot act again. */
    ++state->ticket_id;
    state->last_rc = SXNU_DIAG_TIMEOUT;
    state->phase = SXNU_DIAG_FAILED;
    return SXNU_DIAG_TIMEOUT;
}

static inline int
sxnu_diag_finish(struct sxnu_diag_state *state,
                 const struct sxnu_diag_ticket *ticket, int32_t result, uint64_t now)
{
    int expired;
    if (!sxnu_diag_ticket_current(state, ticket)) return SXNU_DIAG_STALE;
    expired = sxnu_diag_expire(state, ticket, now);
    if (expired != SXNU_DIAG_OK) return expired;
    /* Consumed: a copy of this ticket cannot complete the step a second time. */
    ++state->ticket_id;
    state->last_rc = result;
    state->phase = result == SXNU_DIAG_OK ? SXNU_DIAG_DONE : SXNU_DIAG_FAILED;
    return SXNU_DIAG_OK;
}

static inline int
sxnu_diag_complete(struct sxnu_diag_state *state, int32_t result)
{
    if (!state || state->phase != SXNU_DIAG_RUNNING) return SXNU_DIAG_BAD_STATE;
    state->last_rc = result;
    state->phase = result == SXNU_DIAG_OK ? SXNU_DIAG_DONE : SXNU_DIAG_FAILED;
    return SXNU_DIAG_OK;
}

static inline int
sxnu_diag_cancel(struct sxnu_diag_state *state)
{
    if (!state || (state->phase != SXNU_DIAG_ARMED && state->phase != SXNU_DIAG_QUEUED))
        return SXNU_DIAG_BAD_STATE;
    ++state->ticket_id;   /* a ticket for the dropped step is inert */
    state->phase = SXNU_DIAG_IDLE;
    state->step = 0;
    state->last_rc = SXNU_DIAG_CANCELLED;
    return SXNU_DIAG_OK;
}

static inline int
sxnu_diag_reset(struct sxnu_diag_state *state)
{
    if (!state || (state->phase != SXNU_DIAG_DONE && state->phase != SXNU_DIAG_FAILED))
        return SXNU_DIAG_BAD_STATE;
    state->phase = SXNU_DIAG_IDLE;
    state->step = 0;
    state->last_rc = SXNU_DIAG_OK;
    return SXNU_DIAG_OK;
}

/* A transport session change cancels work that has not begun. Running work is
 * terminally marked failed; completed evidence remains queryable. */
static inline void
sxnu_diag_disconnect(struct sxnu_diag_state *state)
{
    if (!state) return;
    if (state->phase == SXNU_DIAG_ARMED || state->phase == SXNU_DIAG_QUEUED) {
        ++state->ticket_id;
        state->phase = SXNU_DIAG_IDLE;
        state->step = 0;
        state->last_rc = SXNU_DIAG_DISCONNECTED;
    } else if (state->phase == SXNU_DIAG_RUNNING) {
        ++state->ticket_id;
        state->phase = SXNU_DIAG_FAILED;
        state->last_rc = SXNU_DIAG_DISCONNECTED;
    }
}

#endif
