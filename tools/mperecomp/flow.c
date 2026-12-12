/* flow.c - function discovery; see flow.h. */
#include "flow.h"
#include "mpe_decode.h"
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t addr, known, reg[32]; } path_t;

typedef struct {
    const nuon_image_t *img;
    uint8_t *seen[NUON_MAX_SECTS], *func[NUON_MAX_SECTS], *pkt[NUON_MAX_SECTS];   /* one bit per halfword */
    path_t *work; int nwork, capwork;
    mpe_flow_t *out; int capfuncs;
} walk_t;

int mpe_sect_of(const nuon_image_t *img, uint32_t a) {
    for (int i = 0; i < img->nsects; i++)
        if (img->sect[i].file_off && a - img->sect[i].vaddr < img->sect[i].size) return i;
    return -1;
}

static int bit(walk_t *w, uint8_t **map, int s, uint32_t a, int set) {
    if (!map[s]) map[s] = calloc(w->img->sect[s].size / 16 + 1, 1);
    uint32_t h = (a - w->img->sect[s].vaddr) / 2;
    int was = map[s][h >> 3] >> (h & 7) & 1;
    if (set) map[s][h >> 3] |= 1 << (h & 7);
    return was;
}

static void push(walk_t *w, uint32_t a, const path_t *regs) {
    if (w->nwork == w->capwork) w->work = realloc(w->work, (w->capwork = w->capwork * 2 + 64) * sizeof(path_t));
    path_t *p = &w->work[w->nwork++];
    if (regs) *p = *regs; else memset(p, 0, sizeof *p);
    p->addr = a;
}

static void add_func(walk_t *w, uint32_t a) {
    int s = mpe_sect_of(w->img, a);
    if (s < 0) { w->out->outside++; return; }
    if (bit(w, w->func, s, a, 1)) return;
    if (w->out->nfuncs == w->capfuncs) w->out->funcs = realloc(w->out->funcs, (w->capfuncs = w->capfuncs * 2 + 64) * 4);
    w->out->funcs[w->out->nfuncs++] = a;
    push(w, a, NULL);
}

/* split "mn a,b,c" (first line only) into mn and up to 6 operands, in place */
int mpe_split(char *t, char **mn, char *ops[6]) {
    char *nl = strchr(t, '\n'); if (nl) *nl = 0;
    *mn = t;
    char *sp = t + strcspn(t, " ,");     /* "rts,nop" has no space */
    if (!*sp) return 0;
    *sp = 0;
    int n = 0;
    for (char *q = sp + 1; n < 6; ) { ops[n++] = q; q = strchr(q, ','); if (!q) break; *q++ = 0; }
    return n;
}

int mpe_reg_no(const char *op) {      /* "r12" -> 12, else -1 */
    if (op[0] != 'r' || op[1] < '0' || op[1] > '9') return -1;
    char *e; long n = strtol(op + 1, &e, 10);
    return (*e && *e != ')') || n > 31 ? -1 : (int)n;
}

static void walk(walk_t *w, path_t p) {
    uint32_t a = p.addr;
    int slots = -1;                       /* >=0: packets left before the path ends */
    for (;;) {
        int s = mpe_sect_of(w->img, a);
        if (s < 0 || bit(w, w->seen, s, a, 0)) return;
        const coff_sect_t *sec = &w->img->sect[s];
        const uint8_t *base = w->img->coff + sec->file_off;
        uint32_t pkt = a, setmask = 0, setval[32];
        bit(w, w->pkt, s, a, 1);
        char cf[128] = "";
        mpe_insn_t in;
        do {
            if (a - sec->vaddr >= sec->size || mpe_decode(base + (a - sec->vaddr), sec->vaddr + sec->size - a, a, pkt, &in)) return;
            for (uint32_t h = 0; h < in.len; h += 2) bit(w, w->seen, s, a + h, 1);
            w->out->code_bytes += in.len;
            char t[128], *mn, *ops[6];
            mpe_format(&in, t, sizeof t);
            int n = mpe_split(t, &mn, ops), r = n ? mpe_reg_no(ops[n - 1]) : -1;
            if (!strcmp(mn, "bra") || !strcmp(mn, "lbra") || !strcmp(mn, "jmp") || !strcmp(mn, "jsr") ||
                !strcmp(mn, "rts") || !strcmp(mn, "rti")) {
                mpe_format(&in, cf, sizeof cf);
            } else if (r >= 0) {          /* registers written this packet land after it */
                if (!strcmp(mn, "mv_s") && n == 2 && ops[0][0] == '#') {
                    setmask |= 1u << r; setval[r] = (uint32_t)strtoul(ops[0] + 2, NULL, 16);
                } else {
                    setmask &= ~(1u << r); p.known &= ~(1u << r);
                }
            } else if (n && ops[n - 1][0] == 'v' && ops[n - 1][1] >= '0' && ops[n - 1][1] <= '7' && !ops[n - 1][2]) {
                p.known &= ~(0xFu << 4 * (ops[n - 1][1] - '0'));
            }
            a += in.len;
        } while (!in.ends);
        if (cf[0]) {
            char *mn, *ops[6];
            int n = mpe_split(cf, &mn, ops);
            int nop = n && !strcmp(ops[n - 1], "nop");
            int cond = n && ops[0][0] != '#' && ops[0][0] != '(' && strcmp(ops[0], "nop");
            int64_t target = -1;
            for (int k = 0; k < n; k++) {
                if (ops[k][0] == '#') target = strtoul(ops[k] + 2, NULL, 16);
                else if (ops[k][0] == '(') {
                    int r = mpe_reg_no(ops[k] + 1);
                    if (r >= 0 && p.known >> r & 1) target = p.reg[r]; else w->out->indirect++;
                }
            }
            if (!strcmp(mn, "jsr")) { if (target >= 0) add_func(w, (uint32_t)target); }
            else {
                if (target >= 0) { path_t q = p; push(w, (uint32_t)target, &q); }
                if (!cond && slots < 0) slots = nop ? 0 : 2;
            }
        }
        for (int r = 0; r < 32; r++)
            if (setmask >> r & 1) p.known |= 1u << r, p.reg[r] = setval[r];
        if (slots == 0) return;
        if (slots > 0) slots--;
    }
}

static int cmp_u32(const void *x, const void *y) {
    uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y;
    return (a > b) - (a < b);
}

int mpe_flow(const nuon_image_t *img, uint32_t entry, mpe_flow_t *out) {
    walk_t w = { img };
    memset(out, 0, sizeof *out);
    w.out = out;
    add_func(&w, entry);
    while (w.nwork) walk(&w, w.work[--w.nwork]);
    /* Most calls load their target from a table. Non-leaf functions open by
     * saving the return address (ld_s rz,rN): take those packet starts too.
     * ponytail: misses leaf functions reached only through tables; add
     * pointer-table scanning when the emitter needs them. */
    for (int i = 0; i < img->nsects; i++) {
        const coff_sect_t *s = &img->sect[i];
        if (!s->file_off || mpe_sect_of(img, s->vaddr) != i || (!(s->flags & 0x20) && mpe_sect_of(img, entry) != i)) continue;
        int start = 1;
        for (uint32_t a = s->vaddr; a - s->vaddr < s->size; ) {
            mpe_insn_t in; char t[128];
            if (mpe_decode(img->coff + s->file_off + (a - s->vaddr), s->vaddr + s->size - a, a, a, &in)) { a += 2; start = 1; continue; }
            if (start) {
                mpe_format(&in, t, sizeof t);
                mpe_insn_t nx; char u[128] = "";
                uint32_t b = a + in.len;
                if (!strncmp(t, "ld_s rz,", 8) && b - s->vaddr < s->size &&
                    !mpe_decode(img->coff + s->file_off + (b - s->vaddr), s->vaddr + s->size - b, b, b, &nx))
                    mpe_format(&nx, u, sizeof u);
                /* the frame push that follows; data rarely decodes this way */
                if ((!strncmp(u, "sub #", 5) && strstr(u, ",r31")) || !strcmp(u, "nop")) add_func(&w, a);
            }
            a += in.len; start = in.ends;
        }
    }
    while (w.nwork) walk(&w, w.work[--w.nwork]);
    /* Jump and call tables: two or more consecutive aligned words, the first
     * pointing at code we walked or right after it (the halfword before was
     * walked), the rest at decodable code up to 64 bytes past the first,
     * mark entry points. Ballistic's sine dispatch jumps through
     * $8029_bbd8 into the tail that follows a jmp (r0) nothing else reaches.
     * Repeat until no new code turns up. ponytail: a lone pointer is not
     * trusted, and tables into code far from any walked code are missed. */
    for (int found = 1; found; ) {
        found = 0;
        for (int i = 0; i < img->nsects; i++) {
            const coff_sect_t *s = &img->sect[i];
            if (!s->file_off) continue;
            const uint8_t *b = img->coff + s->file_off;
            uint32_t run[64]; int n = 0;
            for (uint32_t o = 0; o + 4 <= s->size + 4; o += 4) {
                uint32_t v = o + 4 <= s->size ? (uint32_t)b[o] << 24 | b[o + 1] << 16 | b[o + 2] << 8 | b[o + 3] : 1;
                int t = mpe_sect_of(img, v);
                mpe_insn_t in;
                if (t >= 0 && !(v & 1) && n < 64 && w.seen[t] &&
                    (n ? v - run[0] <= 64 && !mpe_decode(img->coff + img->sect[t].file_off + (v - img->sect[t].vaddr),
                                                         img->sect[t].vaddr + img->sect[t].size - v, v, v, &in)
                       : bit(&w, w.pkt, t, v, 0) || (v > img->sect[t].vaddr && bit(&w, w.seen, t, v - 2, 0) && !bit(&w, w.seen, t, v, 0)))) {
                    run[n++] = v; continue;
                }
                for (int k = 0; n >= 2 && k < n; k++) {
                    int u = mpe_sect_of(img, run[k]);
                    if (!bit(&w, w.func, u, run[k], 0)) { add_func(&w, run[k]); found = 1; }
                }
                n = 0;
            }
        }
        while (w.nwork) walk(&w, w.work[--w.nwork]);
    }
    qsort(out->funcs, out->nfuncs, 4, cmp_u32);
    for (int i = 0; i < img->nsects; i++) {
        if (w.seen[i]) out->sect_bytes += img->sect[i].size;
        free(w.seen[i]); free(w.func[i]); free(w.pkt[i]);
    }
    free(w.work);
    return 0;
}

void mpe_flow_free(mpe_flow_t *f) { free(f->funcs); f->funcs = NULL; }
