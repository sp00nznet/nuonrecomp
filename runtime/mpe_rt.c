/* mpe_rt.c - memory, control registers and dispatch for recompiled code. */
#include "mpe_rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <process.h>
static CRITICAL_SECTION lock_;
static void lock_init(void) { InitializeCriticalSection(&lock_); }
static void lock(void) { EnterCriticalSection(&lock_); }
static void unlock(void) { LeaveCriticalSection(&lock_); }
static void yield_(void) { Sleep(0); }
#else
#include <pthread.h>
#include <sched.h>
#include <time.h>
static pthread_mutex_t lock_ = PTHREAD_MUTEX_INITIALIZER;
static void lock_init(void) {}
static void lock(void) { pthread_mutex_lock(&lock_); }
static void unlock(void) { pthread_mutex_unlock(&lock_); }
static void yield_(void) { sched_yield(); }
#endif

mpe_t *mpe_all[MPE_COUNT];

/* Every MPE has its own local memory and control registers; main bus and
 * system RAM are shared. mpe_init(m, 0) allocates the shared memory. */
int mpe_init(mpe_t *m, int id) {
    static uint8_t *mainbus, *sysram;
    if (!mainbus) {
        lock_init();
        mainbus = calloc(MPE_MAINBUS_SIZE, 1);
        sysram = calloc(MPE_SYSRAM_SIZE, 1);
    }
    memset(m, 0, sizeof *m);
    m->id = id;
    m->unit = &mpe_units[0];
    m->local = calloc(MPE_LOCAL_SIZE, 1);
    m->mainbus = mainbus;
    m->sysram = sysram;
    m->g.sp = 0x20102000u;            /* top of data RAM */
    m->g.cc = CC_C0Z | CC_C1Z;
    m->ctl[0xf0 / 4] = 0xaa;           /* intctl: every interrupt masked */
    if (id == 0) m->ctl[0xb0 / 4] = MPE_MINI_VEC;   /* intvec1: the MiniBIOS jump table sits below it */
    /* configa: Aries 2 MMP and MPE releases, this MPE's number. ponytail:
     * the release is a guess at the common players' chip. */
    m->ctl[0xff0 / 4] = 0x03030000u | (uint32_t)id << 8;
    mpe_all[id] = m;
    return m->local && m->mainbus && m->sysram ? 0 : -1;
}

void mpe_free(mpe_t *m) { free(m->local); mpe_all[m->id] = NULL; }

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

#define CTL(off) m->ctl[(off) / 4]
enum { INTSRC = 0xd0, INTCLR = 0xe0, INTCTL = 0xf0, INTEN1 = 0x100, INTEN1SET = 0x110, INTEN1CLR = 0x120,
       INTEN2SEL = 0x130, COMMINFO = 0x7e0, COMMCTL = 0x7f0, COMMXMIT = 0x800, COMMRECV = 0x810 };
enum { INT_COMMRECV = 1u << 4 };

static uint32_t ctl_rd(mpe_t *m, const mpe_regs_t *o, uint32_t a) {
    if (a == MPE_CTL_UNKNOWN) mpe_trap(m, 0, "read of a control register with no known address");
    uint32_t off = (a & ~3u) - 0x20500000u;
    switch (off) {
    case INTCLR: return 0;
    case INTSRC: return CTL(INTSRC) | (m->recv_full ? INT_COMMRECV : 0);
    case COMMCTL: return (CTL(COMMCTL) & 0x30FFu) | (m->recv_full ? 1u << 31 : 0) | (m->recv_src & 0xFF) << 16;
    case COMMINFO: return (CTL(COMMINFO) & 0xFF) | (m->recv_info & 0xFF) << 16;
    case COMMRECV: case COMMRECV + 4: case COMMRECV + 8: case COMMRECV + 12: {
        uint32_t v = m->recv[(off - COMMRECV) / 4];
        if (off == COMMRECV + 12) { lock(); m->recv_full = 0; unlock(); }   /* reading the last word frees the buffer */
        return v;
    }
    }
    mpe_regs_t snap = *o;
    return *ctl_slot(m, &snap, a & ~3u);
}

static void ctl_wr(mpe_t *m, uint32_t a, uint32_t v) {
    if (a == MPE_CTL_UNKNOWN) mpe_trap(m, 0, "write to a control register with no known address");
    uint32_t off = (a & ~3u) - 0x20500000u;
    switch (off) {
    case INTSRC: lock(); CTL(INTSRC) |= v; unlock(); return;
    case INTCLR: lock(); CTL(INTSRC) &= ~v; unlock(); return;
    case INTCTL:                          /* each mask has a set bit and a clear bit */
        for (int b = 0; b < 8; b += 2) {
            if (v >> (b + 1) & 1) CTL(INTCTL) |= 1u << (b + 1);
            if (v >> b & 1) CTL(INTCTL) &= ~(1u << (b + 1));
        }
        return;
    case 0x510: case 0x610:               /* odmacptr, mdmacptr: run the command now */
        CTL(off) = v;
        mpe_dma(m, v);
        return;
    case INTEN1SET: CTL(INTEN1) |= v; return;
    case INTEN1CLR: CTL(INTEN1) &= ~v; return;
    case COMMRECV: case COMMRECV + 4: case COMMRECV + 8: case COMMRECV + 12: return;   /* read only */
    case COMMXMIT + 12:                   /* writing the last word sends the packet */
        CTL(off) = v;
        mpe_comm_send(m, CTL(COMMCTL) & 0xFF, &CTL(COMMXMIT), CTL(COMMINFO) & 0xFF);
        return;
    }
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
    if (m->unmapped++ < 16) fprintf(stderr, "mpe: unmapped access at 0x%08x on MPE %d (packet %08x, returns to %08x)\n", a, m->id, m->pc, m->rsp ? m->rstack[(m->rsp - 1) & 255] : 0);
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

static mpe_fn find_in(const mpe_unit_t *u, uint32_t a) {
    int lo = 0, hi = u->nfuncs - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (u->funcs[mid].addr == a) return u->funcs[mid].fn;
        if (u->funcs[mid].addr < a) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

/* Remember that size bytes from src now sit at vaddr. A DMA in pieces
 * extends the record it continues; a load over older ones cuts them down to
 * what is left: a head, a tail (which keeps its record's base, so it still
 * names its blob), or both. */
static void cut(mpe_t *m, uint32_t vaddr, uint32_t size, int keep) {
    for (int i = 0; i < 16; i++) {
        uint32_t ov = m->loads[i].vaddr, lo = ov + m->loads[i].skip, hi = ov + m->loads[i].size;
        if (i == keep || !m->loads[i].size || hi <= vaddr || vaddr + size <= lo) continue;
        int tail = vaddr + size < hi, head = lo < vaddr;
        if (tail && head) {                   /* split: the tail goes to a free slot */
            for (int j = 0; j < 16; j++)
                if (j != keep && !m->loads[j].size) { m->loads[j] = m->loads[i]; m->loads[j].skip = vaddr + size - ov; break; }
            m->loads[i].size = vaddr - ov;
        } else if (tail) m->loads[i].skip = vaddr + size - ov;
        else if (head) m->loads[i].size = vaddr - ov;
        else m->loads[i].size = 0;
    }
}

void mpe_note_load(mpe_t *m, uint32_t vaddr, uint32_t size, uint32_t src) {
    if (vaddr + size <= 0x20300000u) return;   /* data RAM: never code to dispatch */
    for (int i = 0; i < 16; i++) {
        uint32_t ov = m->loads[i].vaddr, os = m->loads[i].size;
        if (os && ov + os == vaddr && m->loads[i].src + os == src) {
            m->loads[i].size += size;
            cut(m, vaddr, size, i);
            return;
        }
    }
    cut(m, vaddr, size, -1);
    int free_ = 0;                        /* ponytail: 16 regions; slot 0 is reused */
    for (int i = 0; i < 16; i++) if (!m->loads[i].size) { free_ = i; break; }
    m->loads[free_].vaddr = vaddr; m->loads[free_].size = size; m->loads[free_].src = src; m->loads[free_].skip = 0;
}

/* The function at a. The program's MPE runs the program; a helper runs
 * whichever recompiled blob was last loaded over a. */
static mpe_fn find(mpe_t *m, uint32_t a) {
    if (m->unit == &mpe_units[0]) return find_in(m->unit, a);
    for (int j = 0; j < 16; j++) {
        if (!MPE_LOAD_HOLDS(m->loads[j], a)) continue;
        for (int i = 1; i < mpe_nunits; i++) {
            const mpe_unit_t *u = &mpe_units[i];
            if (u->vaddr != m->loads[j].vaddr || u->src != m->loads[j].src) continue;
            mpe_fn f = find_in(u, a);
            if (!f && u->any) { m->enter = a; f = u->any; }   /* jumped into the middle of its code */
            return f;
        }
    }
    return NULL;
}

/* outside the program's code: the BIOS. Blobs never call out. */
static int is_bios(const mpe_t *m, uint32_t a) {
    const mpe_unit_t *u = m->unit;
    if (a - (MPE_MINI_VEC - 16) < 16) return 1;          /* MiniBIOS jump table, any MPE */
    return u == &mpe_units[0] && (a < u->funcs[0].addr || a > u->funcs[u->nfuncs - 1].addr + 0x100000u);
}

void mpe_call(mpe_t *m, uint32_t a) {
    mpe_fn f = find(m, a);
    m->calls++;
    static int dbg = -1;
    if (dbg < 0) dbg = getenv("MPE_DEBUG") != NULL;
    if (dbg && m->id != 3) fprintf(stderr, "mpe: MPE %d calls %08x (rsp %d)\n", m->id, a, m->rsp);
    if (f) f(m);
    else if (is_bios(m, a)) mpe_bios(m, a);
    else mpe_trap(m, a, "call to an address that is not a discovered function");
}

#define RTOP(m) ((m)->rsp > 0 ? (m)->rstack[((m)->rsp - 1) & 255] : 0xFFFFFFFFu)

/* jmp (rN) / bra out of the function: to the caller's return address it is
 * a return (ld_s rz,r8 ... jmp (r8)); anything else is run by the nearest
 * call site. */
void mpe_jump(mpe_t *m, uint32_t a) { if (a != RTOP(m)) m->jump = a; }
void mpe_return(mpe_t *m, uint32_t rz) { if (rz != RTOP(m)) m->jump = rz; }

#define RET_HOST 0xFFFFFFF0u               /* return address for calls made by host code */

/* a return address further down the stack, above any host call: a return
 * through several levels (a handler that pops its dispatcher's rz) */
static int deeper(const mpe_t *m, uint32_t a) {
    for (int i = m->rsp - 2; i >= 0 && i >= m->rsp - 256; i--) {
        uint32_t r = m->rstack[i & 255];
        if (r == RET_HOST) return 0;
        if (r == a) return 1;
    }
    return 0;
}

void mpe_trampoline(mpe_t *m) {
    while (m->jump) {
        uint32_t a = m->jump;
        m->jump = 0;
        if (a == RTOP(m)) return;           /* jumped back to where the call returns */
        if (deeper(m, a)) { m->jump = a; return; }   /* MPE_LEAVE unwinds to it */
        mpe_call(m, a);
    }
}

void mpe_call_ret(mpe_t *m, uint32_t a) {
    uint32_t rz = m->g.rz;
    m->g.rz = RET_HOST;
    MPE_ENTER(m, RET_HOST);
    mpe_call(m, a);
    MPE_LEAVE(m);
    m->g.rz = rz;
}

/* rti: the ISR returns to the C code it interrupted; clear the hardware
 * mask of the level being served (level 2 nests inside level 1). */
void mpe_rti(mpe_t *m) {
    if (CTL(INTCTL) & 0x20) CTL(INTCTL) &= ~0x20u; else CTL(INTCTL) &= ~0x02u;
}

/* ---- DMA (architecture manual, "DMA Commands"): every transfer is done
 * at once, so a DMA is never seen busy. ---- */
static uint8_t *sys_host(mpe_t *m, uint32_t a, uint32_t n) {
    /* system addresses of MPE n's local memory: $2000_0000 + n * $80_0000 */
    if (a - 0x20000000u < MPE_COUNT * 0x00800000u) {
        uint32_t id = (a - 0x20000000u) >> 23;
        if (!mpe_all[id]) {                   /* first use: give it local memory */
            mpe_t *t = calloc(1, sizeof *t);
            if (!t || mpe_init(t, (int)id)) { free(t); return NULL; }
        }
        return mpe_host(mpe_all[id], 0x20000000u | (a & 0x7FFFFFu), n);
    }
    return mpe_host(m, a, n);
}

/* Pixel (bilinear) DMA, arch.pdf "Pixel transfer command format": flags,
 * SDRAM base, X (length 25-16, start 10-0), Y (the same), then the MPE
 * address, or the pixel itself for DIRECT. The bitmap is XSIZE*8 pixels
 * wide. Pixels sit in SDRAM row by row: only DMA and the video output read
 * a bitmap, so its layout is ours to choose. Writes of types 5 and 6
 * compare Z (ZZZ 1-6, unsigned). ponytail: no
 * backwards or chained transfers, no 4-bit maps; add them when a game draws
 * with them. */
/* bytes a pixel of each transfer type (PPPP) takes in MPE memory and in
 * SDRAM: 2 16-bit, 3 8-bit, 4 32-bit, 5 16-bit + 16-bit Z, 6 32 + 32 Z,
 * 8 32-bit in the MPE stored as 16-bit */
static uint32_t rd32be(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
/* ZZZ: inhibit the write if target Z (t) ? transfer Z (z) */
static int zinhibit(int zzz, uint32_t t, uint32_t z) {
    switch (zzz) {
    case 1: return t < z;  case 2: return t == z; case 3: return t <= z;
    case 4: return t > z;  case 5: return t != z; default: return t >= z;
    }
}
static const uint8_t px_mpe[16] = {0, 0, 2, 1, 4, 4, 8, 0, 4}, px_dram[16] = {0, 0, 2, 1, 4, 4, 8, 0, 2};
int mpe_pixel_dma(mpe_t *m, const uint32_t c[5]) {
    uint32_t flags = c[0], base = c[1], xw = c[2], yw = c[3], in = c[4];
    uint32_t width = (flags >> 16 & 0xFF) * 8, pp = flags >> 4 & 15, mb = px_mpe[pp], db = px_dram[pp];
    uint32_t x0 = xw & 0x7FF, xn = xw >> 16 & 0x3FF, y0 = yw & 0x7FF, yn = yw >> 16 & 0x3FF;
    int rd = flags >> 13 & 1, vert = flags >> 8 & 1, direct = flags >> 27 & 1;
    if ((flags >> 1 & 7) == 7 && (pp == 5 || pp == 6)) mb = db / 2;   /* ZZZ 7: the pixels alone, packed, no Z */
    if (!mb || flags & (1u << 29 | 0x201)) {
        static int logged;
        if (logged++ < 8) fprintf(stderr, "mpe: MPE %d pixel DMA %08x %08x %08x %08x not done\n", m->id, flags, base, xw, yw);
        return -1;
    }
    int zzz = flags >> 1 & 7, zc = !rd && zzz && zzz != 7 && (pp == 5 || pp == 6);
    uint8_t *mem = direct ? NULL : (flags & 1u << 28) ? sys_host(m, in, xn * yn * mb) : mpe_host(m, in, xn * yn * mb);
    if (!direct && !mem) return -1;
    uint8_t px[8] = {(uint8_t)(in >> 24), (uint8_t)(in >> 16), (uint8_t)(in >> 8), (uint8_t)in};
    if (db == 2 && direct) memcpy(px, px + 2, 2);    /* 16-bit direct data is the low half */
    if (db == 8) memcpy(px + 4, px, 4);              /* 32+32: the same word for pixel and Z */
    for (uint32_t y = 0; y < yn; y++) {
        uint8_t *row = mpe_host(m, base + ((y0 + y) * width + x0) * db, xn * db);
        if (!row) return -1;
        for (uint32_t x = 0; x < xn; x++) {
            uint8_t *d = row + x * db, *s = direct ? px : mem + (vert ? x * yn + y : y * xn + x) * mb;
            if (pp == 8 && !direct) {                /* Y8 Cr8 Cb8 x <-> Y6 Cr5 Cb5 */
                if (rd) { unsigned v = d[0] << 8 | d[1]; s[0] = (uint8_t)((v >> 10) << 2); s[1] = (uint8_t)((v >> 5 & 31) << 3); s[2] = (uint8_t)((v & 31) << 3); s[3] = 0; }
                else { unsigned v = (s[0] >> 2) << 10 | (s[1] >> 3) << 5 | s[2] >> 3; d[0] = (uint8_t)(v >> 8); d[1] = (uint8_t)v; }
            } else if (rd) { if (!direct) memcpy(s, d, mb); }
            else if (zc && zinhibit(zzz, pp == 5 ? (uint32_t)(d[2] << 8 | d[3]) : rd32be(d + 4),
                                    pp == 5 ? (uint32_t)(s[2] << 8 | s[3]) : rd32be(s + 4))) continue;
            else memcpy(d, s, mb < db && pp != 8 ? mb : db);
        }
    }
    return 0;
}

int mpe_dma(mpe_t *m, uint32_t cmd) {
    uint32_t flags = mpe_rd32(m, &m->g, cmd), base = mpe_rd32(m, &m->g, cmd + 4), in = mpe_rd32(m, &m->g, cmd + 8);
    uint32_t type = flags >> 14 & 3, rd = flags >> 13 & 1, n = (flags >> 16 & 0xFF) * 4;
    if (type == 3) {
        uint32_t c[5];
        for (int k = 0; k < 5; k++) c[k] = mpe_rd32(m, &m->g, cmd + 4 * k);
        return mpe_pixel_dma(m, c);
    }
    if (type != 0) {
        static int logged;
        if (logged++ < 8) fprintf(stderr, "mpe: MPE %d pixel DMA %08x %08x %08x not done\n", m->id, flags, base, in);
        return -1;
    }
    if (flags & 1u << 27) {               /* DIRECT: the data is the third word */
        uint8_t *d = (flags & 1u << 28) ? sys_host(m, base, n) : mpe_host(m, base, n);
        if (!d) return -1;
        for (uint32_t i = 0; i < n; i += 4) { d[i] = (uint8_t)(in >> 24); d[i + 1] = (uint8_t)(in >> 16); d[i + 2] = (uint8_t)(in >> 8); d[i + 3] = (uint8_t)in; }
        return 0;
    }
    uint8_t *b = sys_host(m, base, n), *i = (flags & 1u << 28) ? sys_host(m, in, n) : mpe_host(m, in, n);
    if (!b || !i) {
        static int logged;
        if (logged++ < 8) fprintf(stderr, "mpe: MPE %d DMA %08x %08x %08x out of range\n", m->id, flags, base, in);
        return -1;
    }
    if (rd) {
        if (flags & 1u << 26) for (uint32_t k = 0; k < n; k += 4) memcpy(i + k, b, 4); else memmove(i, b, n);
        if (!(flags & 1u << 28)) mpe_note_load(m, in, n, base);
        else if (in - 0x20000000u < MPE_COUNT * 0x00800000u)   /* code sent straight to another MPE */
            mpe_note_load(mpe_all[(in - 0x20000000u) >> 23], 0x20000000u | (in & 0x7FFFFFu), n, base);
    } else {
        if (flags & 1u << 26) for (uint32_t k = 0; k < n; k += 4) memcpy(b + k, i, 4); else memmove(b, i, n);
    }
    return 0;
}

/* Called at loop back-edges while any intsrc bit is set. */
void mpe_poll(mpe_t *m) {
    /* ponytail: an ISR that ends in a jump instead of rti would land in the
     * trampoline of the code it interrupted. */
    m->settling = 0;
    if (m->unit == &mpe_units[0]) { mpe_bios_irq(m); return; }   /* the BIOS owns MPE 3's interrupts */
    /* the comm receive source follows the buffer-full signal (level) */
    uint32_t src = CTL(INTSRC) | (m->recv_full ? INT_COMMRECV : 0), ctl = CTL(INTCTL);
    if (!(ctl & 0xa0) && src >> (CTL(INTEN2SEL) & 31) & 1 && CTL(0xc0)) {          /* level 2 */
        CTL(INTCTL) |= 0x20;
        mpe_call(m, CTL(0xc0));
        CTL(INTCTL) &= ~0x20u;
    } else if (!(ctl & 0x2a) && src & CTL(INTEN1) && CTL(0xb0)) {                  /* level 1 */
        CTL(INTCTL) |= 0x02;
        mpe_call(m, CTL(0xb0));
        CTL(INTCTL) &= ~0x02u;
    }
}

/* ---- comm bus: ids 0-3 are the MPEs; other ids are hardware we drop ---- */
int mpe_comm_send(mpe_t *from, int target, const uint32_t p[4], uint32_t info) {
    mpe_t *t = target < MPE_COUNT ? mpe_all[target] : NULL;
    /* comminfo $80-$ff belongs to the MiniBIOS even while user code runs there */
    if (target == 0 && (!(t && t->running) || info >= 0x80)) return mpe_minibios(from, p, info);
    if (!t) {
        static int logged;
        if (logged++ < 8) fprintf(stderr, "mpe: comm packet from MPE %d to id %d dropped: %08x %08x %08x %08x\n",
                                  from->id, target, p[0], p[1], p[2], p[3]);
        return -1;
    }
    for (long spins = 0;; spins++) {      /* wait for the receive buffer to empty */
        lock();
        if (!t->recv_full) break;
        unlock();
        if (spins == 2000000 && getenv("MPE_DEBUG"))
            fprintf(stderr, "mpe: MPE %d waits on MPE %d: calls %llu intsrc %x intctl %x inten2sel %x intvec2 %x r8-r11 %x %x %x %x running %d\n",
                    from->id, t->id, (unsigned long long)t->calls, t->ctl[0xd0 / 4], t->ctl[0xf0 / 4], t->ctl[0x130 / 4], t->ctl[0xc0 / 4],
                    t->g.r[8], t->g.r[9], t->g.r[10], t->g.r[11], t->running);
        MPE_POLL(from);
        yield_();
    }
    memcpy(t->recv, p, 16);
    t->recv_src = from->id; t->recv_info = info; t->recv_full = 1; t->recv_offered = 0;
    unlock();
    return 0;
}

/* ---- the clock: video fields and BIOS timer 0 ---- */
volatile uint32_t mpe_fields;
static uint64_t now_ms(void) {
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
#endif
}
#ifdef _WIN32
static unsigned __stdcall clock_main(void *p)
#else
static void *clock_main(void *p)
#endif
{
    (void)p;
    uint64_t t0 = now_ms(), ticks = 0;
    for (;;) {
        uint64_t ms = now_ms() - t0;
        uint32_t f = (uint32_t)(ms * 60 / 1000);
        uint64_t t = ms / 5;              /* 200 Hz */
        mpe_t *m = mpe_all[3];
        if (m && (f != mpe_fields || t != ticks)) {
            lock();
            if (f != mpe_fields) m->ctl[INTSRC / 4] |= 1u << 31;
            if (t != ticks) m->ctl[INTSRC / 4] |= 1u << 29;
            unlock();
        }
        int new_field = f != mpe_fields;
        mpe_fields = f; ticks = t;
        if (m && new_field) mpe_video_field(m, f);
        static int dbg = -1; static uint64_t last;
        if (dbg < 0) dbg = getenv("MPE_DEBUG") != NULL;
        if (dbg && m && ms - last >= 2000) {    /* where MPE 3 is: its call chain */
            last = ms;
            fprintf(stderr, "mpe: [%llus] MPE 3 calls %llu depth %d:", (unsigned long long)(ms / 1000), (unsigned long long)m->calls, m->rsp);
            for (int i = m->rsp - 1; i >= 0 && i >= m->rsp - 8; i--) fprintf(stderr, " %08x", m->rstack[i & 255]);
            fprintf(stderr, "\n");
        }
#ifdef _WIN32
        Sleep(1);
#else
        struct timespec ts = {0, 1000000}; nanosleep(&ts, NULL);
#endif
    }
#ifdef _WIN32
    return 0;
#else
    return NULL;
#endif
}

void mpe_start_clock(void) {
#ifdef _WIN32
    uintptr_t h = _beginthreadex(NULL, 0, clock_main, NULL, 0, NULL);
    if (h) CloseHandle((HANDLE)h);
#else
    pthread_t t;
    if (!pthread_create(&t, NULL, clock_main, NULL)) pthread_detach(t);
#endif
}

/* ---- MPERun: each MPE runs on its own host thread ---- */
static void run(mpe_t *m, uint32_t pc) {
    m->running = 1;
    mpe_call(m, pc);
    mpe_trampoline(m);
    m->running = 0;
    fprintf(stderr, "mpe: MPE %d stopped after %llu calls\n", m->id, (unsigned long long)m->calls);
}
static uint32_t start_pc[MPE_COUNT];
#ifdef _WIN32
static unsigned __stdcall thread_main(void *p) { mpe_t *m = p; run(m, start_pc[m->id]); return 0; }
#else
static void *thread_main(void *p) { mpe_t *m = p; run(m, start_pc[m->id]); return NULL; }
#endif

int mpe_start(int id, uint32_t pc) {
    mpe_t *m = mpe_all[id];
    if (!m || m->running) return -1;
    m->unit = NULL;                       /* the blob that holds pc and was loaded there */
    for (int i = 1; i < mpe_nunits && !m->unit; i++) {
        const mpe_unit_t *u = &mpe_units[i];
        for (int j = 0; j < 16; j++)
            if (MPE_LOAD_HOLDS(m->loads[j], pc) && m->loads[j].vaddr == u->vaddr && m->loads[j].src == u->src && pc - u->vaddr < u->size) m->unit = u;
    }
    if (!m->unit) {
        for (int j = 0; j < 16; j++)
            if (MPE_LOAD_HOLDS(m->loads[j], pc))
                fprintf(stderr, "mpe: MPE %d runs %08x, in code loaded from %08x that was not recompiled.\n"
                                "     Add to nuon_recomp(): BLOBS name:%x:%x:%x:%x\n", id, pc, m->loads[j].src,
                        m->loads[j].src, m->loads[j].size, m->loads[j].vaddr, pc);
        return -1;
    }
    start_pc[id] = pc;
    m->settling = 1;
#ifdef _WIN32
    uintptr_t h = _beginthreadex(NULL, 0, thread_main, m, 0, NULL);
    if (!h) return -1;
    CloseHandle((HANDLE)h);
#else
    pthread_t t;
    if (pthread_create(&t, NULL, thread_main, m)) return -1;
    pthread_detach(t);
#endif
    /* On hardware a helper finishes its setup long before the starter's next
     * instruction; wait until it reaches its first loop (up to a second). */
    for (int i = 0; i < 1000 && m->settling; i++)
#ifdef _WIN32
        Sleep(1);
#else
        { struct timespec ts = {0, 1000000}; nanosleep(&ts, NULL); }
#endif
    return 0;
}

/* halt: a helper MPE's thread ends; the program's MPE ends the run */
void mpe_halt(mpe_t *m) {
    fprintf(stderr, "mpe: MPE %d halted after %llu calls\n", m->id, (unsigned long long)m->calls);
    if (m->unit == &mpe_units[0]) exit(0);
    m->running = 0;
#ifdef _WIN32
    _endthreadex(0);
#else
    pthread_exit(NULL);
#endif
}

void mpe_trap(mpe_t *m, uint32_t pc, const char *what) {
    fprintf(stderr, "mpe: trap at 0x%08x on MPE %d: %s (after %llu calls)\n", pc, m->id, what, (unsigned long long)m->calls);
    {
        fprintf(stderr, "     calls in progress:");
        for (int i = m->rsp - 1; i >= 0 && i >= m->rsp - 8; i--) fprintf(stderr, " %08x", m->rstack[i & 255]);
        fprintf(stderr, "\n     rz %08x, last pc %08x, loaded:", m->g.rz, m->pc);
        for (int i = 0; i < 16; i++)
            if (m->loads[i].size) fprintf(stderr, " %08x<-%08x+%x", m->loads[i].vaddr, m->loads[i].src, m->loads[i].size);
        fprintf(stderr, "\n");
    }
    exit(3);
}
