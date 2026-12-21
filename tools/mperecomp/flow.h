/* flow.h - function discovery over decoded MPE code.
 *
 * Walks control flow from the entry point: conditional branches fork,
 * unconditional ones end a path after their delay slots, and call targets
 * become new functions. Most calls go through a register (jsr (r4)), so
 * the walker remembers mv_s #imm,rN constants along each path.
 */
#ifndef MPE_FLOW_H
#define MPE_FLOW_H
#include "image.h"

typedef struct {
    uint32_t *funcs;      /* function entry points, sorted */
    int nfuncs;
    int indirect;         /* calls/jumps through a register we could not resolve */
    int outside;          /* call targets outside every section (BIOS, other MPEs) */
    uint32_t code_bytes;  /* bytes reached as code */
    uint32_t sect_bytes;  /* bytes in the sections that code was found in */
    uint32_t *ext; int next;   /* jump and call targets outside the image */
} mpe_flow_t;

int mpe_flow(const nuon_image_t *img, uint32_t entry, mpe_flow_t *out);
/* the same, with extra entry points (e.g. targets other units jump to) */
int mpe_flow_seeded(const nuon_image_t *img, uint32_t entry, const uint32_t *seeds, int nseeds, mpe_flow_t *out);
void mpe_flow_free(mpe_flow_t *f);

/* helpers shared with the emitter */
int mpe_sect_of(const nuon_image_t *img, uint32_t a);       /* first section holding a, or -1 */
int mpe_split(char *t, char **mn, char *ops[6]);             /* "mn a,b" in place -> operand count */
int mpe_reg_no(const char *op);                              /* "r12" or "r12)" -> 12, else -1 */

#endif
