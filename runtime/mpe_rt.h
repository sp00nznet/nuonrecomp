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

typedef void (*mpe_fn)(struct mpe *m);
typedef struct { uint32_t addr; mpe_fn fn; } mpe_func_t;

/* A unit of recompiled code: the program, or a blob it copies into an MPE
 * (generated: mpe_units[0] is the program). */
typedef struct {
    const char *name;
    const mpe_func_t *funcs; int nfuncs;     /* sorted */
    uint32_t entry, src, size, vaddr;
    mpe_fn any;                              /* the whole unit, entered at mpe_t.enter (blobs only) */
} mpe_unit_t;
extern const mpe_unit_t mpe_units[];
extern const int mpe_nunits;

typedef struct mpe {
    mpe_regs_t g;
    uint32_t ctl[0x8000 / 4];        /* other control registers, $2050_0000.. */
    uint8_t *local;                  /* $2000_0000-$204F_FFFF, this MPE's own */
    uint8_t *mainbus;                /* $4000_0000.., shared */
    uint8_t *sysram;                 /* $8000_0000.., shared */
    int id;                          /* MPE number = comm bus id */
    const mpe_unit_t *unit;          /* the code it was started with */
    struct { uint32_t vaddr, size, src, skip; } loads[16];   /* what was copied into local memory, from where;
                                                 * the first skip bytes were since overwritten */
    uint32_t pc;                     /* last packet, with MPE_TRACK_PC */
    uint32_t enter;                  /* where a unit's any function starts */
    uint32_t rstack[256]; int rsp;   /* return addresses of the calls in progress */
    uint32_t jump;                   /* a jump out of a function, run at the nearest call site */
    volatile int running;
    uint32_t recv[4], recv_src, recv_info;   /* comm bus receive buffer */
    volatile int recv_full;
    int recv_offered;                /* the BIOS comm handlers have seen this packet */
    volatile int settling;           /* started, not yet at its first loop back-edge */
    uint32_t unmapped;               /* accesses outside every region */
    uint64_t calls;
} mpe_t;

#define MPE_COUNT 4
extern mpe_t *mpe_all[MPE_COUNT];

#define MPE_LOCAL_SIZE   0x00500000u
#define MPE_MAINBUS_SIZE 0x01000000u
#define MPE_SYSRAM_SIZE  0x01000000u
#define MPE_CTL_UNKNOWN  0xFFFFFFFFu

/* Every packet reads the state as it was when the packet started. */
/* MPE_TRACK_PC: keep the packet address in m->pc, for fault reports */
#ifdef MPE_TRACK_PC
#define MPE_PC(a) (m->pc = (a))
#else
#define MPE_PC(a) ((void)0)
#endif
/* o_ is one per function (declared by the emitter): a copy per block made
 * MSVC frames grow with the function, past the stack for a whole unit */
#define MPE_SNAP o_ = m->g; const mpe_regs_t *o = &o_; (void)o
/* A one-instruction packet cannot race itself: read the live state. Every op
 * reads all of its sources before writing. */
#define MPE_SNAP1 const mpe_regs_t *o = &m->g; (void)o

/* Calls keep a shadow stack of return addresses. An rts or jmp to any other
 * address is a jump: the function returns and the nearest call site runs the
 * target (mpe_trampoline), so chains of jumps do not grow the C stack. */
#define MPE_ENTER(m, ret) ((m)->rstack[(m)->rsp++ & 255] = (ret))
/* a jump still pending after the trampoline returns to an outer call site:
 * leave this function too (see mpe_trampoline) */
#define MPE_LEAVE(m) do { if ((m)->jump) mpe_trampoline(m); (m)->rsp--; if ((m)->jump) return; } while (0)
void mpe_trampoline(mpe_t *m);
void mpe_call_ret(mpe_t *m, uint32_t a);       /* call and run it to its return, for host code */
void mpe_note_load(mpe_t *m, uint32_t vaddr, uint32_t size, uint32_t src);
int  mpe_dma(mpe_t *m, uint32_t cmd);          /* run a DMA command block in m's memory */

/* Interrupts are taken between packets at loop back-edges. */
#define MPE_POLL(m) do { if ((m)->ctl[0xd0 / 4] | (m)->recv_full | (m)->settling) mpe_poll(m); } while (0)
void mpe_poll(mpe_t *m);
extern volatile uint32_t mpe_fields;          /* video fields since start, 60 a second */
void mpe_start_clock(void);                   /* raises the video (60 Hz) and timer 0 (200 Hz) interrupts on MPE 3 */
void mpe_bios_irq(mpe_t *m);
void mpe_video_channel(uint32_t flags, uint32_t base, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
void mpe_video_base(uint32_t flags, uint32_t base);
void mpe_video_field(mpe_t *m, uint32_t field);   /* show the main channel: mpe_video.c */
int  mpe_pixel_dma(mpe_t *m, const uint32_t c[5]);   /* flags, base, x, y, MPE address or pixel */
#define MPE_MINI_VEC 0x8000ff00u     /* MPE 0's intvec1; the MiniBIOS calls are the four words below */
#define MPE_LOAD_HOLDS(l, a) ((l).size && (a) - (l).vaddr >= (l).skip && (a) - (l).vaddr < (l).size)
int  mpe_minibios(mpe_t *from, const uint32_t p[4], uint32_t info);   /* MPE 0 while no code runs there */                  /* the BIOS's level-1 handler on the program's MPE: mpe_bios.c */

int  mpe_init(mpe_t *m, int id);
int  mpe_start(int id, uint32_t pc);          /* MPERun: run MPE id on its own thread */
int  mpe_comm_send(mpe_t *from, int target, const uint32_t p[4], uint32_t info);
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
void mpe_halt(mpe_t *m);                      /* halt: the MPE stops */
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
