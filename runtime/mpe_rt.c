/* mpe_rt.c - memory, control registers and dispatch for recompiled code. */
#include "mpe_rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int mpe_init(mpe_t *m) {
    memset(m, 0, sizeof *m);
    m->local = calloc(MPE_LOCAL_SIZE, 1);
    m->mainbus = calloc(MPE_MAINBUS_SIZE, 1);
    m->sysram = calloc(MPE_SYSRAM_SIZE, 1);
    m->g.sp = 0x20102000u;            /* top of MPE0 data RAM */
    m->g.cc = CC_C0Z | CC_C1Z;
    return m->local && m->mainbus && m->sysram ? 0 : -1;
}

void mpe_free(mpe_t *m) { free(m->local); free(m->mainbus); free(m->sysram); }

/* host pointer for a plain memory address, or NULL (control registers, holes) */
uint8_t *mpe_host(mpe_t *m, uint32_t a, uint32_t n) {
#define IN_(base, size) (n <= (size) && a - (base) <= (size) - n)
    if (IN_(0x20000000u, MPE_LOCAL_SIZE)) return m->local + (a - 0x20000000u);
    if (IN_(0x40000000u, MPE_MAINBUS_SIZE)) return m->mainbus + (a - 0x40000000u);
    if (IN_(0x80000000u, MPE_SYSRAM_SIZE)) return m->sysram + (a - 0x80000000u);
    return NULL;
#undef IN_
}

int mpe_load(mpe_t *m, uint32_t addr, const uint8_t *data, uint32_t len) {
    uint8_t *p = mpe_host(m, addr, len);
    if (!p) return -1;
    memcpy(p, data, len);
    return 0;
}

static int is_ctl(uint32_t a) { return a - 0x20500000u < 0x8000u; }

static uint32_t *ctl_slot(mpe_t *m, mpe_regs_t *g, uint32_t a) {
    uint32_t off = a - 0x20500000u;
    if (off >= 0x300 && off < 0x500 && !(off & 15)) return &g->r[(off - 0x300) >> 4];
    switch (off) {
    case 0x040: return &g->cc;
    case 0x080: return &g->rz;
    case 0x1e0: return &g->rc0;
    case 0x1f0: return &g->rc1;
    case 0x200: return &g->rx;
    case 0x210: return &g->ry;
    case 0x250: return &g->ru;
    case 0x260: return &g->rv;
    case 0x2c0: return &g->svshift;
    case 0x2d0: return &g->acshift;
    case 0x2e0: return &g->sp;
    }
    return &m->ctl[off >> 2];
}

static uint32_t ctl_rd(mpe_t *m, const mpe_regs_t *o, uint32_t a) {
    if (a == MPE_CTL_UNKNOWN) mpe_trap(m, 0, "read of a control register with no known address");
    mpe_regs_t snap = *o;
    return *ctl_slot(m, &snap, a & ~3u);
}

static void ctl_wr(mpe_t *m, uint32_t a, uint32_t v) {
    if (a == MPE_CTL_UNKNOWN) mpe_trap(m, 0, "write to a control register with no known address");
    uint32_t *p = ctl_slot(m, &m->g, a & ~3u);
    if (p == &m->g.rc0 || p == &m->g.rc1) {          /* counters drive c0z/c1z */
        *p = v & 0xFFFF;
        uint32_t f = p == &m->g.rc0 ? CC_C0Z : CC_C1Z;
        m->g.cc = (m->g.cc & ~f) | (*p ? 0 : f);
        return;
    }
    *p = v;
}

static void unmapped(mpe_t *m, uint32_t a) {
    if (m->unmapped++ < 16) fprintf(stderr, "mpe: unmapped access at 0x%08x\n", a);
}

uint32_t mpe_rd32(mpe_t *m, const mpe_regs_t *o, uint32_t a) {
    if (is_ctl(a) || a == MPE_CTL_UNKNOWN) return ctl_rd(m, o, a);
    uint8_t *p = mpe_host(m, a, 4);
    if (!p) { unmapped(m, a); return 0; }
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

uint32_t mpe_rd16(mpe_t *m, const mpe_regs_t *o, uint32_t a) {
    if (is_ctl(a) || a == MPE_CTL_UNKNOWN) return ctl_rd(m, o, a) >> (a & 2 ? 0 : 16) & 0xFFFF;
    uint8_t *p = mpe_host(m, a, 2);
    if (!p) { unmapped(m, a); return 0; }
    return (uint32_t)p[0] << 8 | p[1];
}

uint32_t mpe_rd8(mpe_t *m, const mpe_regs_t *o, uint32_t a) {
    if (is_ctl(a)) return ctl_rd(m, o, a) >> (8 * (3 - (a & 3))) & 0xFF;
    uint8_t *p = mpe_host(m, a, 1);
    if (!p) { unmapped(m, a); return 0; }
    return p[0];
}

void mpe_wr32(mpe_t *m, uint32_t a, uint32_t v) {
    if (is_ctl(a) || a == MPE_CTL_UNKNOWN) { ctl_wr(m, a, v); return; }
    uint8_t *p = mpe_host(m, a, 4);
    if (!p) { unmapped(m, a); return; }
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

void mpe_wr16(mpe_t *m, uint32_t a, uint32_t v) {
    if (is_ctl(a) || a == MPE_CTL_UNKNOWN) mpe_trap(m, a, "16-bit control register write");
    uint8_t *p = mpe_host(m, a, 2);
    if (!p) { unmapped(m, a); return; }
    p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v;
}

static mpe_fn find(uint32_t a) {
    int lo = 0, hi = mpe_nfuncs - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (mpe_funcs[mid].addr == a) return mpe_funcs[mid].fn;
        if (mpe_funcs[mid].addr < a) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

void mpe_call(mpe_t *m, uint32_t a) {
    mpe_fn f = find(a);
    m->calls++;
    if (f) f(m);
    else if (a < mpe_funcs[0].addr || a > mpe_funcs[mpe_nfuncs - 1].addr + 0x100000u) mpe_bios(m, a);
    else mpe_trap(m, a, "call to an address that is not a discovered function");
}

/* A jump out of a function is run as a call followed by a return, so deep
 * chains of tail jumps grow the C stack (ponytail). A jump to code that is
 * not a function start is taken as a return through a saved rz (Ballistic:
 * ld_s rz,r8 ... jmp (r8)): the C caller resumes at its return label.
 * ponytail: we do not check the address really is the caller's return point. */
void mpe_jump(mpe_t *m, uint32_t a) {
    if (find(a) || a < mpe_funcs[0].addr || a > mpe_funcs[mpe_nfuncs - 1].addr + 0x100000u) mpe_call(m, a);
}
void mpe_return(mpe_t *m, uint32_t rz) { (void)m; (void)rz; }
void mpe_rti(mpe_t *m) { (void)m; }

void mpe_trap(mpe_t *m, uint32_t pc, const char *what) {
    fprintf(stderr, "mpe: trap at 0x%08x: %s (after %llu calls)\n", pc, what, (unsigned long long)m->calls);
    exit(3);
}
