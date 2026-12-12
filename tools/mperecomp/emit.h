/* emit.h - MPE code -> C; see emit.c. */
#ifndef MPE_EMIT_H
#define MPE_EMIT_H
#include "flow.h"

/* Writes code_000.c .. code_<nfiles-1>.c, funcs.h, funcs.c and shapes.txt
 * into outdir. 0 on success. */
int mpe_emit(const nuon_image_t *img, const mpe_flow_t *flow, const char *outdir, int nfiles);

#endif
