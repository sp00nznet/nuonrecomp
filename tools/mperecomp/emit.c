/* emit.c - MPE code -> C.
 *
 * One C function per discovered function. Each function walks its own code
 * (branches, not calls), so a tail shared by two functions is emitted in
 * both; every branch is a local goto. A packet reads a snapshot of the
 * register state taken at its start (o) and writes the live state (m->g):
 * that is the VLIW rule, all sources read before any result lands.
 *
 * Delay slots: the two packets after a taken ECU instruction are copied
 * inline before the transfer, with any ECU instruction in them dropped (the
 * hardware ignores those); the untaken path runs them as ordinary packets.
 * The `,nop` forms have no slots.
 *
 * Instructions become calls op_<mnemonic>_<operand kinds>(m, o, ...), which
 * runtime/mpe_ops.h implements; shapes.txt in the output lists every shape
 * emitted, with counts.
 */
#include "emit.h"
#include "mpe_decode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef struct {
    uint32_t addr, next;
    int n, ecu, bad;                  /* ecu: index of the ECU instruction or -1 */
    mpe_insn_t in[8];
    char txt[8][128];
} pkt_t;

static const char *const ECU[] = {"bra", "lbra", "jmp", "jsr", "rts", "rti", NULL};
static const char *const COND[] = {"ne", "eq", "lt", "le", "gt", "ge", "c0ne", "c1ne", "c0eq", "c1eq",
    "cc", "hs", "cs", "lo", "vc", "vs", "mvc", "mvs", "hi", "ls", "pl", "mi", "t", "modmi", "modpl",
    "modge", "modlt", "cf0lo", "cf0hi", "cf1lo", "cf1hi", NULL};

/* control registers, offsets from $2050_0000 (NUON architecture manual) */
static const struct { const char *name; uint32_t off; } CTL[] = {
    {"mpectl",0x000},{"excepsrc",0x010},{"excepclr",0x020},{"excephalten",0x030},{"cc",0x040},{"rcc",0x040},
    {"pcfetch",0x050},{"pcroute",0x060},{"pcexec",0x070},{"rz",0x080},{"rzi1",0x090},{"rzi2",0x0a0},
    {"intvec1",0x0b0},{"intvec2",0x0c0},{"intsrc",0x0d0},{"intclr",0x0e0},{"intctl",0x0f0},
    {"inten1",0x100},{"inten1set",0x110},{"inten1clr",0x120},{"inten2sel",0x130},{"rc0",0x1e0},
    {"rc1",0x1f0},{"rx",0x200},{"ry",0x210},{"xyrange",0x220},{"xybase",0x230},{"xyctl",0x240},
    {"ru",0x250},{"rv",0x260},{"uvrange",0x270},{"uvbase",0x280},{"uvctl",0x290},{"linpixctl",0x2a0},
    {"clutbase",0x2b0},{"svshift",0x2c0},{"acshift",0x2d0},{"sp",0x2e0},{"dabreak",0x2f0},
    {"odmactl",0x500},{"odmacptr",0x510},{"mdmactl",0x600},{"mdmacptr",0x610},{"comminfo",0x7e0},
    {"commctl",0x7f0},{"commxmit",0x800},{"commrecv",0x810},{"configa",0xff0},{"configb",0xff4},
    {"dcachectl",0xff8},{"icachectl",0xffc},{"vdmactla",0x1100},{"vdmactlb",0x1110},
    {"vdmaptra",0x1120},{"vdmaptrb",0x1130},{NULL,0}};

static int in_list(const char *s, const char *const *l) {
    for (; *l; l++) if (!strcmp(s, *l)) return 1;
    return 0;
}

static int read_pkt(const nuon_image_t *img, uint32_t a, pkt_t *p) {
    memset(p, 0, sizeof *p);
    p->addr = a; p->ecu = -1;
    int s = mpe_sect_of(img, a);
    if (s < 0) { p->bad = 1; return -1; }
    const coff_sect_t *sec = &img->sect[s];
    const uint8_t *base = img->coff + sec->file_off;
    uint32_t at = a;
    do {
        mpe_insn_t *in = &p->in[p->n];
        if (p->n == 8 || at - sec->vaddr >= sec->size ||
            mpe_decode(base + (at - sec->vaddr), sec->vaddr + sec->size - at, at, a, in)) { p->bad = 1; return -1; }
        mpe_format(in, p->txt[p->n], sizeof p->txt[0]);
        char *nl = strchr(p->txt[p->n], '\n'); if (nl) *nl = 0;      /* dec flags: in->dec */
        char t[128], *mn, *ops[6];
        strcpy(t, p->txt[p->n]);
        mpe_split(t, &mn, ops);
        if (in_list(mn, ECU)) p->ecu = p->n;
        at += in->len;
        p->n++;
    } while (!p->in[p->n - 1].ends);
    p->next = at;
    return 0;
}

typedef struct {
    int cond;                 /* 0: always */
    char condname[8];
    int nop, kind;            /* kind: 'b' branch/jump, 'j' jsr, 'r' rts, 'i' rti */
    int reg;                  /* target register, or -1 */
    uint32_t target;
} ecu_t;

static void parse_ecu(const char *txt, ecu_t *e) {
    char t[128], *mn, *ops[6];
    strcpy(t, txt);
    int n = mpe_split(t, &mn, ops);
    memset(e, 0, sizeof *e);
    e->reg = -1;
    e->kind = !strcmp(mn, "jsr") ? 'j' : !strcmp(mn, "rts") ? 'r' : !strcmp(mn, "rti") ? 'i' : 'b';
    for (int k = 0; k < n; k++) {
        if (!strcmp(ops[k], "nop")) e->nop = 1;
        else if (ops[k][0] == '#') e->target = (uint32_t)strtoul(ops[k] + (ops[k][1] == '$' ? 2 : 1), NULL, ops[k][1] == '$' ? 16 : 10);
        else if (ops[k][0] == '(') e->reg = mpe_reg_no(ops[k] + 1);
        else if (in_list(ops[k], COND) && strcmp(ops[k], "t")) { e->cond = 1; snprintf(e->condname, sizeof e->condname, "%s", ops[k]); }
    }
}

/* The 32-bit ld_s/st_s/ld_sv/st_sv/ld_v/st_v/st_p forms carry a 13-bit
 * address field (insn bits 0-7 low, 21-25 high). The disassembler names only
 * control registers and prints ??register for the rest, so decode the field
 * itself. Layout measured with the SDK assembler: the field counts in units
 * of the access size, field bits 8-12 are the low 5 bits of the count and
 * bits 0-5 the next 6, bits 6-7 pick the region (dtrom, dtram, control
 * registers; ponytail: 11 is assumed to be $2060_0000, never seen). */
/* the address of a 13-bit field already back at its instruction bits */
static uint32_t abs_addr(uint32_t raw, const char *mn) {
    static const uint32_t region[4] = {0x20000000u, 0x20100000u, 0x20500000u, 0x20600000u};
    uint32_t size = strstr(mn, "_sv") ? 8 : strstr(mn, "_v") ? 16 : strstr(mn, "_p") || strstr(mn, "_w") ? 2 : 4;
    uint32_t f = (raw & 0xFF) | (raw >> 21 & 31) << 8;
    return region[f >> 6 & 3] | ((f & 63) << 5 | (f >> 8 & 31)) * size;
}
static int64_t strtab_addr(const mpe_opdef_t *o, uint32_t x, const char *mn) {
    uint32_t raw = 0;                     /* the field back at its instruction bits */
    for (int j = 0; j < o->nbits; j++) {
        if (o->bits[j] > 25 || (o->bits[j] > 7 && o->bits[j] < 21)) return -1;
        raw |= (x >> j & 1u) << o->bits[j];
    }
    return abs_addr(raw, mn);
}

/* operand -> kind letter and C argument; 0 if unknown */
static int operand(const mpe_insn_t *in, int opk, const char *op, char *kind, char *arg, size_t n, int *unknown_ctl) {
    long v; char *e;
    if (op[0] == 'r' && (v = strtol(op + 1, &e, 10), e != op + 1 && !*e)) { *kind = 'r'; snprintf(arg, n, "%ld", v); return 1; }
    if (op[0] == 'v' && (v = strtol(op + 1, &e, 10), e != op + 1 && !*e)) { *kind = 'v'; snprintf(arg, n, "%ld", v); return 1; }
    if (op[0] == '#') {
        unsigned long u = op[1] == '$' ? strtoul(op + 2, NULL, 16) : (unsigned long)strtol(op + 1, NULL, 10);
        *kind = 'i'; snprintf(arg, n, "0x%08lxu", u & 0xFFFFFFFFul); return 1;
    }
    if (op[0] && (op[0] == '>' || op[0] == '<') && op[1] == '>' && op[2] == '#') {   /* ">>#$0e" is hex, ">>#14" decimal */
        *kind = op[0] == '>' ? 's' : 'R';
        snprintf(arg, n, "%ld", op[3] == '$' ? strtol(op + 4, NULL, 16) : strtol(op + 3, NULL, 10)); return 1;
    }
    if (!strncmp(op, ">>r", 3)) { *kind = 'S'; snprintf(arg, n, "%d", atoi(op + 3)); return 1; }
    if (!strncmp(op, "<>r", 3)) { *kind = 'Q'; snprintf(arg, n, "%d", atoi(op + 3)); return 1; }
    if (!strcmp(op, ">>acshift")) { *kind = 'A'; snprintf(arg, n, "0"); return 1; }
    if (!strcmp(op, ">>svshift")) { *kind = 'V'; snprintf(arg, n, "0"); return 1; }
    if (!strcmp(op, "(xy)")) { *kind = 'X'; snprintf(arg, n, "0"); return 1; }
    if (!strcmp(op, "(uv)")) { *kind = 'U'; snprintf(arg, n, "0"); return 1; }
    if (op[0] == '(' && mpe_reg_no(op + 1) >= 0) { *kind = 'm'; snprintf(arg, n, "%d", mpe_reg_no(op + 1)); return 1; }
    for (int i = 0; CTL[i].name; i++)
        if (!strcmp(op, CTL[i].name)) { *kind = 'k'; snprintf(arg, n, "0x%08xu", 0x20500000u + CTL[i].off); return 1; }
    if (op[0] >= 'a' && op[0] <= 'z' || op[0] == '?') {     /* a control register we have no address for */
        int64_t a = -1;
        /* st_s #imm,addr (8 bytes): the prefix word carries the region (bits
         * 3-4) and the low two bits of the count; measured with llama on
         * every long address of dtrom, dtram and the control registers */
        if (in->len == 8 && !strcmp(op, "??register") &&
                 (!strcmp(in->form->mn, "st_s") || !strcmp(in->form->mn, "ld_s"))) {
            uint32_t pw = (uint32_t)(in->raw >> 32), w = (uint32_t)in->raw;
            static const uint32_t rg[4] = {0x20000000u, 0x20100000u, 0x20500000u, 0};
            uint32_t cnt = ((w >> 5 & 7) << 5 | (w >> 21 & 31)) << 2 | (pw & 3);
            if (rg[pw >> 3 & 3]) a = rg[pw >> 3 & 3] + 4 * cnt;
        }
        else if (opk < in->form->nops && in->form->ops[opk].kind == OP_STRTAB) a = strtab_addr(&in->form->ops[opk], (uint32_t)in->val[opk], in->form->mn);
        /* forms the disassembler always prints as ??register (ld_w): the
         * table has no field, so read the same bits from the word itself */
        else if (opk < in->form->nops && in->form->ops[opk].kind == OP_CONST && in->len == 4 && !strcmp(op, "??register"))
            a = abs_addr((uint32_t)in->raw, in->form->mn);
        *kind = 'k';
        if (a >= 0) snprintf(arg, n, "0x%08xu", (uint32_t)a);
        else { snprintf(arg, n, "MPE_CTL_UNKNOWN"); (*unknown_ctl)++; }
        return 1;
    }
    return 0;
}

/* ---- shape histogram ---- */
typedef struct { char key[48]; int n; } shape_t;
static shape_t *shapes; static int nshapes, capshapes;
static void count_shape(const char *k) {
    for (int i = 0; i < nshapes; i++) if (!strcmp(shapes[i].key, k)) { shapes[i].n++; return; }
    if (nshapes == capshapes) shapes = realloc(shapes, (capshapes = capshapes * 2 + 64) * sizeof *shapes);
    snprintf(shapes[nshapes].key, sizeof shapes[0].key, "%s", k); shapes[nshapes++].n = 1;
}
static int by_count(const void *a, const void *b) { return ((const shape_t *)b)->n - ((const shape_t *)a)->n; }

typedef struct { int unknown_ctl, bad_ops, traps; } stats_t;

/* Units that overlap at different load addresses (a resident whose tail is
 * overlay space, and the overlays loaded there) share addresses: a call
 * into the shared part goes to whatever is loaded now, so it dispatches at
 * run time instead of linking to this unit's copy. Units at the same load
 * address are alternatives, never loaded together. */
static const mpe_unit_in_t *units; static int nunits, cur;
static int shadowed(uint32_t t) {
    for (int k = 0; k < nunits; k++) {
        const coff_sect_t *s = &units[k].img.sect[0];
        if (k != cur && s->vaddr != units[cur].img.sect[0].vaddr && t - s->vaddr < s->size) return 1;
    }
    return 0;
}

/* the non-ECU instructions of a packet (and their dec flags) */
static void emit_ops(FILE *f, const pkt_t *p, stats_t *st) {
    for (int i = 0; i < p->n; i++) {
        if (i != p->ecu) {
            char t[128], *mn, *ops[6];
            strcpy(t, p->txt[i]);
            int n = mpe_split(t, &mn, ops);
            if (strcmp(mn, "nop") && strcmp(mn, "pad")) {
                char kinds[8] = "", args[6][32], call[256];
                int ok = 1;
                for (int k = 0; k < n; k++) ok &= operand(&p->in[i], k, ops[k], &kinds[k], args[k], sizeof args[k], &st->unknown_ctl);
                kinds[n] = 0;
                if (!ok) { fprintf(f, "\tmpe_trap(m, 0x%08xu, \"%s\");\n", p->addr, p->txt[i]); st->bad_ops++; }
                else {
                    int c = snprintf(call, sizeof call, "op_%s_%s(m, o", mn, n ? kinds : "");
                    for (int k = 0; k < n; k++) c += snprintf(call + c, sizeof call - c, ", %s", args[k]);
                    /* a shape the runtime lacks traps when reached instead of breaking the build */
                    fprintf(f, "#ifdef op_%s_%s\n\t%s);\n#else\n\tmpe_trap(m, 0x%08xu, \"no runtime op: %s\");\n#endif\n",
                            mn, n ? kinds : "", call, p->addr, p->txt[i]);
                    char key[48]; snprintf(key, sizeof key, "%s_%s", mn, kinds); count_shape(key);
                }
            }
        }
        if (p->in[i].dec & 1) fprintf(f, "\top_dec_rc0(m, o);\n");
        if (p->in[i].dec & 2) fprintf(f, "\top_dec_rc1(m, o);\n");
    }
}

static const char *pfx = "";    /* function-name prefix of the unit being emitted */

/* ---- per-function local walk ---- */
typedef struct {
    const nuon_image_t *img;
    const mpe_flow_t *flow;
    uint32_t *list; int nlist, caplist;
    uint8_t *seen[NUON_MAX_SECTS];
    uint32_t *touched; int ntouched, captouched;
} fn_t;

static int mark(fn_t *w, uint32_t a) {       /* 1 if newly added */
    int s = mpe_sect_of(w->img, a);
    if (s < 0) return 0;
    if (!w->seen[s]) w->seen[s] = calloc(w->img->sect[s].size / 16 + 1, 1);
    uint32_t h = (a - w->img->sect[s].vaddr) / 2;
    if (w->seen[s][h >> 3] >> (h & 7) & 1) return 0;
    w->seen[s][h >> 3] |= 1 << (h & 7);
    if (w->ntouched == w->captouched) w->touched = realloc(w->touched, (w->captouched = w->captouched * 2 + 256) * 4);
    w->touched[w->ntouched++] = a;
    if (w->nlist == w->caplist) w->list = realloc(w->list, (w->caplist = w->caplist * 2 + 256) * 4);
    w->list[w->nlist++] = a;
    return 1;
}

static int has(fn_t *w, uint32_t a) {
    int s = mpe_sect_of(w->img, a);
    if (s < 0 || !w->seen[s]) return 0;
    uint32_t h = (a - w->img->sect[s].vaddr) / 2;
    return w->seen[s][h >> 3] >> (h & 7) & 1;
}

static void clear(fn_t *w) {
    for (int i = 0; i < w->ntouched; i++) {
        uint32_t a = w->touched[i]; int s = mpe_sect_of(w->img, a);
        uint32_t h = (a - w->img->sect[s].vaddr) / 2;
        w->seen[s][h >> 3] &= ~(1 << (h & 7));
    }
    w->ntouched = 0; w->nlist = 0;
}

static int is_func(const mpe_flow_t *fl, uint32_t a) {
    int lo = 0, hi = fl->nfuncs - 1;
    while (lo <= hi) { int mid = (lo + hi) / 2; if (fl->funcs[mid] == a) return 1; if (fl->funcs[mid] < a) lo = mid + 1; else hi = mid - 1; }
    return 0;
}

/* address after the delay slots of the ECU packet p (or p->next for ,nop) */
static uint32_t after_slots(const nuon_image_t *img, const pkt_t *p, int nop, pkt_t slot[2]) {
    uint32_t a = p->next;
    if (nop) return a;
    for (int i = 0; i < 2; i++) { read_pkt(img, a, &slot[i]); if (slot[i].bad) return 0; a = slot[i].next; }
    return a;
}

static void walk_fn(fn_t *w, uint32_t entry) {
    mark(w, entry);
    for (int i = 0; i < w->nlist; i++) {
        pkt_t p, slot[2];
        if (read_pkt(w->img, w->list[i], &p)) continue;
        if (p.ecu < 0) { mark(w, p.next); continue; }
        ecu_t e; parse_ecu(p.txt[p.ecu], &e);
        uint32_t ret = after_slots(w->img, &p, e.nop, slot);
        if (e.cond) mark(w, p.next);
        if (e.kind == 'b' && e.reg < 0 && mpe_sect_of(w->img, e.target) >= 0) mark(w, e.target);
        if (e.kind == 'j' && ret) mark(w, ret);
    }
}

static int cmp_u32(const void *x, const void *y) {
    uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y;
    return (a > b) - (a < b);
}

static void emit_slots(FILE *f, const pkt_t slot[2], int nop, stats_t *st) {
    if (nop) return;
    for (int i = 0; i < 2; i++) {
        if (slot[i].bad) { fprintf(f, "\t\tmpe_trap(m, 0x%08xu, \"delay slot\");\n", slot[i].addr); st->traps++; return; }
        fprintf(f, "\t\t{ /* delay slot %08x */ MPE_PC(0x%08xu);\n\t\t%s;\n", slot[i].addr, slot[i].addr, slot[i].n == 1 ? "MPE_SNAP1" : "MPE_SNAP");
        emit_ops(f, &slot[i], st);
        fprintf(f, "\t\t}\n");
    }
}

/* any: the unit's whole code in one function, entered through the switch
 * at m->enter (a jump into the middle of another function) */
static void emit_fn(FILE *f, fn_t *w, uint32_t entry, stats_t *st, int any) {
    if (any) for (int i = 0; i < w->flow->nfuncs; i++) walk_fn(w, w->flow->funcs[i]);
    else walk_fn(w, entry);
    qsort(w->list, w->nlist, 4, cmp_u32);
    int jumps = any;
    if (any) fprintf(f, "void f_%sany(mpe_t *m) {\n\tmpe_regs_t o_; (void)o_;\n\tuint32_t jt_ = m->enter;\n\tgoto J_;\n", pfx);
    else fprintf(f, "void f_%s%08x(mpe_t *m) {\n\tmpe_regs_t o_; (void)o_;\n\tuint32_t jt_ = 0; (void)jt_;\n\tgoto L_%08x;\n", pfx, entry, entry);
    for (int i = 0; i < w->nlist; i++) {
        pkt_t p, slot[2];
        uint32_t a = w->list[i];
        fprintf(f, "L_%08x:; MPE_PC(0x%08xu);\n", a, a);
        if (read_pkt(w->img, a, &p)) { fprintf(f, "\tmpe_trap(m, 0x%08xu, \"undecodable\"); return;\n", a); st->traps++; continue; }
        fprintf(f, "\t{\n\t%s;\n", p.n == 1 ? "MPE_SNAP1" : "MPE_SNAP");
        emit_ops(f, &p, st);
        int falls = 1;
        if (p.ecu >= 0) {
            ecu_t e; parse_ecu(p.txt[p.ecu], &e);
            uint32_t ret = after_slots(w->img, &p, e.nop, slot);
            fprintf(f, "\t/* %s */\n", p.txt[p.ecu]);
            fprintf(f, e.cond ? "\tif (MPE_COND_%s(o)) {\n" : "\t{\n", e.condname);
            if (e.reg >= 0) fprintf(f, "\t\tuint32_t t_ = o->r[%d];\n", e.reg);
            else if (e.kind == 'r') fprintf(f, "\t\tuint32_t t_ = o->rz;\n");
            if (e.kind == 'j') {
                if (!ret) { fprintf(f, "\t\tmpe_trap(m, 0x%08xu, \"jsr slots\"); return;\n", a); st->traps++; }
                else {
                    fprintf(f, "\t\tm->g.rz = 0x%08xu;\n", ret);
                    emit_slots(f, slot, e.nop, st);
                    fprintf(f, "\t\tMPE_ENTER(m, 0x%08xu);\n", ret);
                    if (e.reg >= 0) fprintf(f, "\t\tmpe_call(m, t_);\n");
                    else if (is_func(w->flow, e.target) && !shadowed(e.target)) fprintf(f, "\t\tf_%s%08x(m);\n", pfx, e.target);
                    else fprintf(f, "\t\tmpe_call(m, 0x%08xu);\n", e.target);
                    fprintf(f, "\t\tMPE_LEAVE(m);\n");
                    fprintf(f, "\t\tgoto L_%08x;\n", ret);
                }
            } else {
                emit_slots(f, slot, e.nop, st);
                if (e.kind == 'r') fprintf(f, "\t\tmpe_return(m, t_); return;\n");
                else if (e.kind == 'i') fprintf(f, "\t\tmpe_rti(m); return;\n");
                else if (e.reg >= 0) { fprintf(f, "\t\tjt_ = t_; goto J_;\n"); jumps = 1; }   /* a switch, or out */
                else if (has(w, e.target)) fprintf(f, e.target <= a ? "\t\tMPE_POLL(m); goto L_%08x;\n" : "\t\tgoto L_%08x;\n", e.target);   /* interrupts land on back-edges */
                else fprintf(f, "\t\tmpe_jump(m, 0x%08xu); return;\n", e.target);
            }
            fprintf(f, "\t}\n");
            falls = e.cond;
        }
        fprintf(f, "\t}\n");
        if (falls && !(i + 1 < w->nlist && w->list[i + 1] == p.next))
            fprintf(f, has(w, p.next) ? "\tgoto L_%08x;\n" : "\tmpe_jump(m, 0x%08xu); return;\n", p.next);
    }
    /* jmp (rN): one of this function's own labels (a switch through a table
     * loaded at run time), else out of the function */
    if (jumps) {
        fprintf(f, "J_:\n\tswitch (jt_) {\n");
        for (int j = 0; j < w->nlist; j++) fprintf(f, "\tcase 0x%08xu: MPE_POLL(m); goto L_%08x;\n", w->list[j], w->list[j]);
        fprintf(f, "\t}\n\tmpe_jump(m, jt_); return;\n");
    }
    fprintf(f, "}\n\n");
    clear(w);
}

int mpe_emit(const mpe_unit_in_t *u, int nu, const char *outdir, int nfiles) {
    fn_t w = {0};
    stats_t st = {0};
    char path[1024];
    FILE *f = NULL;
    long long total = 0, done = 0;
    for (int k = 0; k < nu; k++) total += u[k].flow.nfuncs;
    units = u; nunits = nu;
    int k = 0, i = 0;
    for (int n = 0; n < nfiles; n++) {      /* a fixed file count, so build systems know the outputs */
        snprintf(path, sizeof path, "%s/code_%03d.c", outdir, n);
        if (!(f = fopen(path, "w"))) { fprintf(stderr, "mperecomp: cannot write %s\n", path); return -1; }
        fprintf(f, "/* generated by mperecomp emit; do not commit */\n#include \"mpe_ops.h\"\n#include \"funcs.h\"\n\n");
        for (; done < total * (n + 1) / nfiles; done++, i++) {
            while (i >= u[k].flow.nfuncs) { i = 0; k++; }
            if (w.img != &u[k].img) {           /* next unit */
                for (int s = 0; s < NUON_MAX_SECTS; s++) { free(w.seen[s]); w.seen[s] = NULL; }
                w.img = &u[k].img; w.flow = &u[k].flow; pfx = u[k].prefix; cur = k;
            }
            emit_fn(f, &w, u[k].flow.funcs[i], &st, 0);
            if (k && i + 1 == u[k].flow.nfuncs) emit_fn(f, &w, 0, &st, 1);
        }
        fclose(f);
    }
    snprintf(path, sizeof path, "%s/funcs.h", outdir);
    if (!(f = fopen(path, "w"))) return -1;
    fprintf(f, "/* generated by mperecomp emit */\n#include \"mpe_rt.h\"\n");
    for (k = 0; k < nu; k++)
        for (i = 0; i < u[k].flow.nfuncs; i++) fprintf(f, "void f_%s%08x(mpe_t *m);\n", u[k].prefix, u[k].flow.funcs[i]);
    for (k = 1; k < nu; k++) fprintf(f, "void f_%sany(mpe_t *m);\n", u[k].prefix);
    fclose(f);
    snprintf(path, sizeof path, "%s/funcs.c", outdir);
    if (!(f = fopen(path, "w"))) return -1;
    fprintf(f, "/* generated by mperecomp emit */\n#include \"funcs.h\"\n");
    for (k = 0; k < nu; k++) {
        fprintf(f, "static const mpe_func_t funcs_%d[] = {\n", k);
        for (i = 0; i < u[k].flow.nfuncs; i++) fprintf(f, "\t{0x%08xu, f_%s%08x},\n", u[k].flow.funcs[i], u[k].prefix, u[k].flow.funcs[i]);
        fprintf(f, "};\n");
    }
    fprintf(f, "const mpe_unit_t mpe_units[] = {\n");
    for (k = 0; k < nu; k++)
        fprintf(f, "\t{\"%s\", funcs_%d, %d, 0x%08xu, 0x%08xu, 0x%08xu, 0x%08xu, %s%s%s},\n", u[k].name, k, u[k].flow.nfuncs,
                u[k].img.entry, u[k].src, u[k].size, u[k].img.sect[0].vaddr, k ? "f_" : "NULL", k ? u[k].prefix : "", k ? "any" : "");
    fprintf(f, "};\nconst int mpe_nunits = %d;\n", nu);
    fclose(f);
    qsort(shapes, nshapes, sizeof *shapes, by_count);
    snprintf(path, sizeof path, "%s/shapes.txt", outdir);
    if ((f = fopen(path, "w"))) { for (int j = 0; j < nshapes; j++) fprintf(f, "%7d %s\n", shapes[j].n, shapes[j].key); fclose(f); }
    printf("%lld functions in %d unit%s -> %s (%d shapes, %d unknown control registers, %d unparsed operands, %d traps)\n",
           total, nu, nu == 1 ? "" : "s", outdir, nshapes, st.unknown_ctl, st.bad_ops, st.traps);
    for (int s = 0; s < NUON_MAX_SECTS; s++) free(w.seen[s]);
    free(w.list); free(w.touched); free(shapes); shapes = NULL; nshapes = capshapes = 0;
    return 0;
}
