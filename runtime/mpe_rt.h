/* mpe_rt.h - runtime for recompiled MPE code.
 *
 * Generated code (mperecomp emit) calls into this: register state, memory,
 * control registers, condition tests and call dispatch. Semantics follow the
 * public NUON architecture manual (SDK2 docs); see docs/RUNTIME.md.
 */
#ifndef MPE_RT_H
#define MPE_RT_H
#include <stdint.h>

/* cc bits */
enum { CC_Z = 1, CC_C = 2, CC_V = 4, CC_N = 8, CC_MV = 16, CC_C0Z = 32, CC_C1Z = 64,
       CC_MODGE = 128, CC_MODMI = 256, CC_CF0 = 512, CC_CF1 = 1024 };

/* the state instructions read through the packet snapshot */
typedef struct {
    uint32_t r[32];
    uint32_t cc, rz, rc0, rc1, rx, ry, ru, rv, sp, acshift, svshift;
} mpe_regs_t;

typedef struct mpe {
    mpe_regs_t g;
    uint32_t ctl[0x8000 / 4];        /* other control registers, $2050_0000.. */
    uint8_t *local;                  /* $2000_0000-$204F_FFFF */
    uint8_t *mainbus;                /* $4000_0000.. */
    uint8_t *sysram;                 /* $8000_0000.. */
    uint32_t unmapped;               /* accesses outside every region */
    uint64_t calls;
} mpe_t;

#define MPE_LOCAL_SIZE   0x00500000u
#define MPE_MAINBUS_SIZE 0x01000000u
#define MPE_SYSRAM_SIZE  0x01000000u
#define MPE_CTL_UNKNOWN  0xFFFFFFFFu

/* Every packet reads the state as it was when the packet started. */
#define MPE_SNAP mpe_regs_t o_ = m->g; const mpe_regs_t *o = &o_; (void)o
/* A one-instruction packet cannot race itself: read the live state. Every op
 * reads all of its sources before writing. */
#define MPE_SNAP1 const mpe_regs_t *o = &m->g; (void)o

typedef void (*mpe_fn)(mpe_t *m);
typedef struct { uint32_t addr; mpe_fn fn; } mpe_func_t;
extern const mpe_func_t mpe_funcs[];   /* generated, sorted */
extern const int mpe_nfuncs;
extern const uint32_t mpe_entry;

int  mpe_init(mpe_t *m);
void mpe_free(mpe_t *m);
int  mpe_load(mpe_t *m, uint32_t addr, const uint8_t *data, uint32_t len);

uint32_t mpe_rd8(mpe_t *m, const mpe_regs_t *o, uint32_t a);
uint32_t mpe_rd16(mpe_t *m, const mpe_regs_t *o, uint32_t a);
uint32_t mpe_rd32(mpe_t *m, const mpe_regs_t *o, uint32_t a);
void mpe_wr32(mpe_t *m, uint32_t a, uint32_t v);
void mpe_wr16(mpe_t *m, uint32_t a, uint32_t v);

void mpe_call(mpe_t *m, uint32_t addr);       /* jsr to a computed address */
void mpe_jump(mpe_t *m, uint32_t addr);       /* jump out of the current function */
void mpe_return(mpe_t *m, uint32_t rz);
void mpe_rti(mpe_t *m);
void mpe_trap(mpe_t *m, uint32_t pc, const char *what);
void mpe_bios(mpe_t *m, uint32_t addr);       /* call outside the program: mpe_bios.c */
uint8_t *mpe_host(mpe_t *m, uint32_t a, uint32_t n);   /* host pointer to n plain bytes, or NULL */

/* conditions, from the cc snapshot */
#define F_(f) ((o->cc & (f)) != 0)
#define MPE_COND_ne(o)    (!F_(CC_Z))
#define MPE_COND_eq(o)    (F_(CC_Z))
#define MPE_COND_lt(o)    (F_(CC_N) != F_(CC_V))
#define MPE_COND_le(o)    (F_(CC_Z) || F_(CC_N) != F_(CC_V))
#define MPE_COND_gt(o)    (!F_(CC_Z) && F_(CC_N) == F_(CC_V))
#define MPE_COND_ge(o)    (F_(CC_N) == F_(CC_V))
#define MPE_COND_c0ne(o)  (!F_(CC_C0Z))
#define MPE_COND_c1ne(o)  (!F_(CC_C1Z))
#define MPE_COND_c0eq(o)  (F_(CC_C0Z))
#define MPE_COND_c1eq(o)  (F_(CC_C1Z))
#define MPE_COND_cc(o)    (!F_(CC_C))
#define MPE_COND_hs(o)    (!F_(CC_C))
#define MPE_COND_cs(o)    (F_(CC_C))
#define MPE_COND_lo(o)    (F_(CC_C))
#define MPE_COND_vc(o)    (!F_(CC_V))
#define MPE_COND_vs(o)    (F_(CC_V))
#define MPE_COND_mvc(o)   (!F_(CC_MV))
#define MPE_COND_mvs(o)   (F_(CC_MV))
#define MPE_COND_hi(o)    (!F_(CC_C) && !F_(CC_Z))
#define MPE_COND_ls(o)    (F_(CC_C) || F_(CC_Z))
#define MPE_COND_pl(o)    (!F_(CC_N))
#define MPE_COND_mi(o)    (F_(CC_N))
#define MPE_COND_modmi(o) (F_(CC_MODMI))
#define MPE_COND_modpl(o) (!F_(CC_MODMI))
#define MPE_COND_modge(o) (F_(CC_MODGE))
#define MPE_COND_modlt(o) (!F_(CC_MODGE))
#define MPE_COND_cf0lo(o) (!F_(CC_CF0))
#define MPE_COND_cf0hi(o) (F_(CC_CF0))
#define MPE_COND_cf1lo(o) (!F_(CC_CF1))
#define MPE_COND_cf1hi(o) (F_(CC_CF1))

#endif
