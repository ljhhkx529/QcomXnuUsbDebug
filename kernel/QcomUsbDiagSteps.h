/* SPDX-License-Identifier: MIT
 * The compiled-in step catalogue for the diagnostic provider.
 *
 * The runbook's rule is that a request may advance one indivisible step with a fixed operation id and nothing from the
 * host beyond that id: no addresses, no lengths, no cache modes. The catalogue below is that list. A step that is not in
 * it cannot be requested, and the step that writes to shared memory exists only when the build says so, which is the
 * higher gate the runbook asks for before any write reaches the hardware.
 */
#ifndef QCOM_USB_DIAG_STEPS_H
#define QCOM_USB_DIAG_STEPS_H

#include "kernel/QcomUsbDiagnostic.h"

enum sxnu_diag_step_id {
    SXNU_DIAG_STEP_NONE = 0,
    SXNU_DIAG_STEP_NOOP = 1,               /* G1.1: answer a constant */
    SXNU_DIAG_STEP_NOOP_THREAD = 2,        /* G1.2: a worker that exits immediately */
    SXNU_DIAG_STEP_LOG_SMALL = 3,          /* G1.3: fixed 32- and 64-byte messages */
    SXNU_DIAG_STEP_DESCRIPTOR_CREATE = 4,  /* G2.1a */
    SXNU_DIAG_STEP_DESCRIPTOR_RELEASE = 5, /* G2.1b */
    SXNU_DIAG_STEP_MAP_CREATE = 6,         /* G2.2 */
    SXNU_DIAG_STEP_READ_TOC = 7,           /* G2.3 */
    SXNU_DIAG_STEP_READ_PARTITION = 8,     /* G2.4a */
    SXNU_DIAG_STEP_READ_ITEM = 9,          /* G2.4b */
    SXNU_DIAG_STEP_UNMAP = 10,             /* G2.5 */
    SXNU_DIAG_STEP_HWLOCK_IDENTIFY = 11,   /* G3.1: read the lock slot, change nothing */
    SXNU_DIAG_STEP_HWLOCK_CYCLE = 12,      /* G3.2: acquire and release; writes the lock register */
    SXNU_DIAG_STEP_SMEM_ALLOCATE = 13,     /* G5: one real allocation; writes shared memory */
    SXNU_DIAG_STEP_COUNT = 14
};

struct sxnu_diag_step {
    const char *name;
    unsigned touches_smem : 1;   /* reads or maps shared memory */
    unsigned touches_mmio : 1;   /* reads or writes a register window */
    unsigned writes : 1;         /* changes state the DSP or the next boot can observe */
    unsigned implemented : 1;    /* the worker actually performs it, rather than reporting success for nothing */
};

/* The catalogue entry, or NULL for an id that is not compiled in. */
const struct sxnu_diag_step *sxnu_diag_step_info(unsigned id);

/* Queues one fixed step. Refuses an unknown id, and refuses a writing step unless the build allows it. */
int sxnu_diag_next_id(struct sxnu_diag_state *state, unsigned id);

/* The ladder a single DIAGNEXT walks: the step that follows `completed`, or SXNU_DIAG_STEP_NONE at the end. The verb
 * grammar carries no argument, so the order is a property of the provider rather than something the host can choose. */
unsigned sxnu_diag_step_after(unsigned completed);

#endif
