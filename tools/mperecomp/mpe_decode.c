/* mpe_decode.c - see mpe_decode.h. */
#include "mpe_decode.h"
#include <stdio.h>
#include <string.h>

#include "mpe_forms.inc"

/* Forms the SDK assembler accepts but its disassembler prints as .dc.w, so
 * the measured table cannot have them. Encodings from llama:
 * rti (rzi1),nop = $f233, rti (rzi2),nop = $f235 (end-of-packet bit set). */
static const uint64_t hand_v[] = {0x2ull}, hand_e[] = {0x2ull};
static const mpe_form_t hand_forms[] = {
    {2,0xffffull,0xf233ull,1,{15},hand_v,hand_e,"rti",3,{{OP_CONST,0,0,"",0,0,0,0,0},{OP_CONST,0,0,"rzi1",0,0,0,0,0},{OP_CONST,0,0,"nop",0,0,0,0,0}}},
    {2,0xffffull,0xf235ull,1,{15},hand_v,hand_e,"rti",3,{{OP_CONST,0,0,"",0,0,0,0,0},{OP_CONST,0,0,"rzi2",0,0,0,0,0},{OP_CONST,0,0,"nop",0,0,0,0,0}}},
};

static uint32_t field(uint64_t v, const uint8_t *bits, int n) {
    uint32_t f = 0;
    for (int i = 0; i < n; i++) f |= (uint32_t)((v >> bits[i]) & 1) << i;
    return f;
}

/* Does the instruction at p (len bytes) close its packet? One rule per
 * class, measured with the oracle (docs/ENCODING.md):
 *   0x0000-0x3FFF  16-bit ALU short forms: always
 *   0x4000-0x7FFF  16-bit: never;  0xC000-0xFFFF: always (bit 15)
 *   0x80xx-0x83xx  nop/breakpoint: bit 8
 *   0x88xx-0x8Fxx  32-bit prefix: decided by the instruction after it
 *   0x90xx-0x9Fxx  32-bit: when the second halfword's top nibble is 0xB */
static int ends_packet(const uint8_t *p, int len) {
    if (p[0] >= 0x88 && p[0] <= 0x8F && len > 4) return ends_packet(p + 4, len - 4);
    if (len == 4) return (p[2] >> 4) == 0xB;
    if (p[0] < 0x40) return 1;
    if (p[0] < 0x80) return 0;
    if (p[0] < 0x84) return p[0] & 1;
    return p[0] >= 0xC0;
}

/* forms that can start with each first byte, in table order */
static uint16_t *by_byte[256];
static int by_count[256];

static void build_index(void) {
    static uint16_t pool[256 * 8192];
    int used = 0;
    for (int b = 0; b < 256; b++) {
        by_byte[b] = pool + used;
        for (int i = 0; i < mpe_nforms; i++) {
            int sh = 8 * (mpe_forms[i].len - 1);
            if ((((uint64_t)b << sh) & (mpe_forms[i].mask >> sh << sh)) == (mpe_forms[i].match >> sh << sh) && used < 256 * 8192)
                pool[used++] = (uint16_t)i, by_count[b]++;
        }
    }
}

int mpe_decode(const uint8_t *p, size_t avail, uint32_t addr, uint32_t pkt, mpe_insn_t *out) {
    if (!by_byte[0]) build_index();   /* ponytail: not thread-safe; call once up front if that matters */
    if (!avail) return -1;
    uint64_t v = 0, acc[9] = {0};             /* acc[n] = first n bytes, big-endian */
    for (int n = 1; n <= 8 && (size_t)n <= avail; n++) { v = v << 8 | p[n - 1]; acc[n] = v; }

    for (int j = 0; j < by_count[p[0]]; j++) {   /* longest, most specific first */
        const mpe_form_t *f = &mpe_forms[by_byte[p[0]][j]];
        if (f->len > avail) continue;
        uint64_t w = acc[f->len];
        if ((w & f->mask) != f->match) continue;
        uint32_t e = field(w, f->endbits, f->nend);
        if (!((f->valid[e / 64] >> (e % 64)) & 1)) continue;
        int ok = 1;
        memset(out, 0, sizeof *out);
        for (int k = 0; k < f->nops && ok; k++) {
            const mpe_opdef_t *o = &f->ops[k];
            uint32_t x = field(w, o->bits, o->nbits);
            out->val[k] = -1;
            switch (o->kind) {
            case OP_CONST: out->name[k] = o->tmpl; break;
            case OP_STRTAB: out->name[k] = o->strs[x]; out->val[k] = x; ok = o->strs[x] != NULL; break;
            case OP_NUMTAB:
                ok = o->vals[x] >= 0;
                out->val[k] = (uint32_t)(o->vals[x] + (o->pcrel ? pkt : 0));
                break;
            case OP_LINEAR: {
                uint32_t r = o->zero;
                for (int b = 0; b < o->nbits; b++) if ((x >> b) & 1) r += o->w[b];
                out->val[k] = (uint32_t)(r + (o->pcrel ? pkt : 0));
                break;
            }
            }
        }
        if (!ok) continue;
        out->form = f;
        out->addr = addr;
        out->raw = w;
        out->len = f->len;
        out->ends = (uint8_t)ends_packet(p, f->len);
        /* RCU ops (0x74-0x7B, bit 15 aside) carry two decrement flags in
         * their last bits, also after a 32-bit prefix */
        const uint8_t *r = p + f->len - 2;
        if ((r[0] & 0x7F) >= 0x74 && (r[0] & 0x7F) <= 0x7B && (f->len == 2 || (p[0] >= 0x88 && p[0] <= 0x8F && f->len == 6)))
            out->dec = (uint8_t)(((r[1] >> 1) & 1) | ((r[1] & 1) << 1));
        return 0;
    }
    for (int j = 0; j < 2 && avail >= 2; j++)
        if ((uint32_t)(p[0] << 8 | p[1]) == hand_forms[j].match) {
            memset(out, 0, sizeof *out);
            for (int k = 0; k < 3; k++) { out->name[k] = hand_forms[j].ops[k].tmpl; out->val[k] = -1; }
            out->form = &hand_forms[j]; out->addr = addr; out->len = 2; out->ends = 1;
            return 0;
        }
    return -1;
}

void mpe_format(const mpe_insn_t *in, char *buf, size_t n) {
    const mpe_form_t *f = in->form;
    size_t at = (size_t)snprintf(buf, n, "%s", f->mn);
    for (int k = 0; k < f->nops && at < n; k++) {
        const mpe_opdef_t *o = &f->ops[k];
        at += (size_t)snprintf(buf + at, n - at, "%c", k ? ',' : ' ');
        if (at >= n) break;
        if (o->kind == OP_CONST || o->kind == OP_STRTAB)
            at += (size_t)snprintf(buf + at, n - at, "%s", in->name[k]);
        else
            at += (size_t)snprintf(buf + at, n - at, o->tmpl, (int)(uint32_t)in->val[k]);
    }
    if ((in->dec & 1) && at < n) at += (size_t)snprintf(buf + at, n - at, "\n\tdec rc0");
    if ((in->dec & 2) && at < n) snprintf(buf + at, n - at, "\n\tdec rc1");
}
