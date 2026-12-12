/* emit.h - MPE code -> C; see emit.c. */
#ifndef MPE_EMIT_H
#define MPE_EMIT_H
#include "flow.h"

/* One unit of code: the program itself, or a blob the program copies into
 * an MPE's local memory and runs there (src/size: where it sits in the
 * program; img: a one-section view of it at its run address). */
typedef struct {
    const char *name, *prefix;    /* prefix of its C function names: "" for the program */
    nuon_image_t img;
    mpe_flow_t flow;
    uint32_t src, size;
} mpe_unit_in_t;

/* Writes code_000.c .. code_<nfiles-1>.c, funcs.h, funcs.c (mpe_units[]) and
 * shapes.txt into outdir. 0 on success. */
int mpe_emit(const mpe_unit_in_t *u, int nu, const char *outdir, int nfiles);

#endif
