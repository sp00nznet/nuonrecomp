/* mpe_ops.h - MPE instruction semantics for generated code.
 *
 * op_<mnemonic>_<operand kinds>(m, o, operands...) in printed operand order:
 *   r scalar register   v vector register   i immediate   k control register address
 *   m (rN) address      s >>#n              S >>rN        R <>#n
 *   A >>acshift
 * Sources come from the packet snapshot o; results go to m->g. Flags follow
 * the per-instruction tables of the NUON architecture manual.
 */
#ifndef MPE_OPS_H
#define MPE_OPS_H
#include "mpe_rt.h"

#define R(i) (o->r[i])
#define W(i, v) (m->g.r[i] = (v))

static inline void setf(mpe_t *m, uint32_t mask, uint32_t val) { m->g.cc = (m->g.cc & ~mask) | val; }
static inline uint32_t zn(uint32_t r) { return (r ? 0 : CC_Z) | (r >> 31 ? CC_N : 0); }
static inline int sx6(uint32_t s) { return (int32_t)(s << 26) >> 26; }
static inline int sx7(uint32_t s) { return (int32_t)(s << 25) >> 25; }

/* >> is right for positive counts, left for negative */
static inline uint32_t ashv(uint32_t x, int n) {
    if (n >= 32) return (uint32_t)((int32_t)x >> 31);
    if (n <= -32) return 0;
    return n >= 0 ? (uint32_t)((int32_t)x >> n) : x << -n;
}
static inline uint32_t lshv(uint32_t x, int n) {
    if (n >= 32 || n <= -32) return 0;
    return n >= 0 ? x >> n : x << -n;
}
static inline uint32_t rotv(uint32_t x, int n) { n &= 31; return n ? (x >> n) | (x << (32 - n)) : x; }

/* ---- ALU arithmetic: z n c v ---- */
static inline void add_(mpe_t *m, int d, uint32_t a, uint32_t b) {
    uint32_t r = a + b;
    W(d, r);
    setf(m, CC_Z | CC_N | CC_C | CC_V, zn(r) | (r < a ? CC_C : 0) | ((~(a ^ b) & (a ^ r)) >> 31 ? CC_V : 0));
}
static inline uint32_t subf(uint32_t a, uint32_t b, uint32_t r) {   /* r = a - b */
    return zn(r) | (a < b ? CC_C : 0) | (((a ^ b) & (a ^ r)) >> 31 ? CC_V : 0);
}
static inline void sub_(mpe_t *m, int d, uint32_t a, uint32_t b) {
    uint32_t r = a - b;
    if (d >= 0) W(d, r);
    setf(m, CC_Z | CC_N | CC_C | CC_V, subf(a, b, r));
}
#define op_add_rr(m, o, i, k)       add_(m, k, R(k), R(i))
#define op_add_ir(m, o, n, k)       add_(m, k, R(k), n)
#define op_add_irr(m, o, n, j, k)   add_(m, k, n, R(j))
#define op_add_rrr(m, o, i, j, k)   add_(m, k, R(i), R(j))
#define op_add_rsr(m, o, i, s, k)   add_(m, k, R(k), ashv(R(i), s))
#define op_add_isr(m, o, n, s, k)   add_(m, k, R(k), ashv(n, s))
#define op_sub_rr(m, o, i, k)       sub_(m, k, R(k), R(i))
#define op_sub_ir(m, o, n, k)       sub_(m, k, R(k), n)
#define op_sub_irr(m, o, n, j, k)   sub_(m, k, R(j), n)
#define op_sub_rrr(m, o, i, j, k)   sub_(m, k, R(j), R(i))
#define op_sub_rir(m, o, i, n, k)   sub_(m, k, n, R(i))
#define op_sub_rsr(m, o, i, s, k)   sub_(m, k, R(k), ashv(R(i), s))
#define op_sub_isr(m, o, n, s, k)   sub_(m, k, R(k), ashv(n, s))
#define op_cmp_rr(m, o, i, j)       sub_(m, -1, R(j), R(i))
#define op_cmp_ir(m, o, n, j)       sub_(m, -1, R(j), n)
#define op_cmp_ri(m, o, i, n)       sub_(m, -1, n, R(i))
#define op_neg_r(m, o, k)           sub_(m, k, 0, R(k))

/* with carry: z only stays set if the result is zero (multiword compares) */
static inline void addwc_(mpe_t *m, const mpe_regs_t *o, int d, uint32_t a, uint32_t b) {
    uint64_t s = (uint64_t)a + b + ((o->cc & CC_C) != 0);
    uint32_t r = (uint32_t)s;
    W(d, r);
    setf(m, CC_Z | CC_N | CC_C | CC_V, (r == 0 && (o->cc & CC_Z) ? CC_Z : 0) | (r >> 31 ? CC_N : 0) |
         (s >> 32 ? CC_C : 0) | ((~(a ^ b) & (a ^ r)) >> 31 ? CC_V : 0));
}
static inline void subwc_(mpe_t *m, const mpe_regs_t *o, int d, uint32_t a, uint32_t b) {
    uint32_t c = (o->cc & CC_C) != 0, r = a - b - c;
    W(d, r);
    setf(m, CC_Z | CC_N | CC_C | CC_V, (r == 0 && (o->cc & CC_Z) ? CC_Z : 0) | (r >> 31 ? CC_N : 0) |
         ((uint64_t)a < (uint64_t)b + c ? CC_C : 0) | (((a ^ b) & (a ^ r)) >> 31 ? CC_V : 0));
}
#define op_addwc_ir(m, o, n, k)       addwc_(m, o, k, R(k), n)
#define op_subwc_ir(m, o, n, k)       subwc_(m, o, k, R(k), n)
#define op_addwc_rrr(m, o, i, j, k)   addwc_(m, o, k, R(i), R(j))
#define op_subwc_rrr(m, o, i, j, k)   subwc_(m, o, k, R(j), R(i))
#define op_cmpwc_rr(m, o, i, j)       subwc_(m, o, -1, R(j), R(i))
#define op_cmpwc_ir(m, o, n, j)       subwc_(m, o, -1, R(j), n)
#define op_cmpwc_ri(m, o, i, n)       subwc_(m, o, -1, n, R(i))

static inline void op_abs_r(mpe_t *m, const mpe_regs_t *o, int k) {
    uint32_t x = R(k), r = (int32_t)x < 0 ? 0u - x : x;
    W(k, r);
    setf(m, CC_Z | CC_N | CC_C | CC_V, zn(r) | (x >> 31 ? CC_C : 0) | (r >> 31 ? CC_V : 0));
}
#define op_abs_r op_abs_r

/* ---- ALU logic: z n set, v cleared, c unchanged ---- */
static inline void logic_(mpe_t *m, int d, uint32_t r) {
    if (d >= 0) W(d, r);
    setf(m, CC_Z | CC_N | CC_V, zn(r));
}
#define op_and_rr(m, o, i, k)       logic_(m, k, R(k) & R(i))
#define op_and_irr(m, o, n, j, k)   logic_(m, k, (n) & R(j))
#define op_and_rrr(m, o, i, j, k)   logic_(m, k, R(i) & R(j))
#define op_and_iRr(m, o, n, q, k)   logic_(m, k, rotv(n, q) & R(k))
#define op_and_rSr(m, o, i, j, k)   logic_(m, k, lshv(R(i), sx6(R(j))) & R(k))
#define op_or_rr(m, o, i, k)        logic_(m, k, R(k) | R(i))
#define op_or_irr(m, o, n, j, k)    logic_(m, k, (n) | R(j))
#define op_or_rrr(m, o, i, j, k)    logic_(m, k, R(i) | R(j))
#define op_or_iRr(m, o, n, q, k)    logic_(m, k, rotv(n, q) | R(k))
#define op_or_rsr(m, o, i, s, k)    logic_(m, k, lshv(R(i), s) | R(k))
#define op_or_rSr(m, o, i, j, k)    logic_(m, k, lshv(R(i), sx6(R(j))) | R(k))
#define op_eor_rr(m, o, i, k)       logic_(m, k, R(k) ^ R(i))
#define op_eor_ir(m, o, n, k)       logic_(m, k, R(k) ^ (n))
#define op_eor_irr(m, o, n, j, k)   logic_(m, k, (n) ^ R(j))
#define op_eor_rrr(m, o, i, j, k)   logic_(m, k, R(i) ^ R(j))
#define op_eor_iRr(m, o, n, q, k)   logic_(m, k, rotv(n, q) ^ R(k))
/* >>rj: shift by a register, <>rj: rotate by a register */
#define op_and_iSr(m, o, n, j, k)   logic_(m, k, lshv(n, sx6(R(j))) & R(k))
#define op_or_iSr(m, o, n, j, k)    logic_(m, k, lshv(n, sx6(R(j))) | R(k))
#define op_eor_rSr(m, o, i, j, k)   logic_(m, k, lshv(R(i), sx6(R(j))) ^ R(k))
#define op_ftst_iSr(m, o, n, j, k)  logic_(m, -1, lshv(n, sx6(R(j))) & R(k))
#define op_ftst_rsr(m, o, i, s, k)  logic_(m, -1, lshv(R(i), s) & R(k))
#define op_and_rQr(m, o, i, j, k)   logic_(m, k, rotv(R(i), (int)R(j)) & R(k))
#define op_or_rQr(m, o, i, j, k)    logic_(m, k, rotv(R(i), (int)R(j)) | R(k))
#define op_eor_rQr(m, o, i, j, k)   logic_(m, k, rotv(R(i), (int)R(j)) ^ R(k))
#define op_cmp_rsr(m, o, i, s, k)   sub_(m, -1, R(k), ashv(R(i), s))
#define op_cmp_isr(m, o, n, s, k)   sub_(m, -1, R(k), ashv(n, s))
#define op_ftst_ir(m, o, n, j)      logic_(m, -1, (n) & R(j))
#define op_ftst_iRr(m, o, n, q, j)  logic_(m, -1, rotv(n, q) & R(j))
#define op_copy_rr(m, o, i, k)      logic_(m, k, R(i))
#define op_rot_rrr(m, o, j, i, k)   logic_(m, k, rotv(R(i), (int)R(j)))
#define op_rot_irr(m, o, n, i, k)   logic_(m, k, rotv(R(i), (int)(n)))

static inline void op_btst_ir(mpe_t *m, const mpe_regs_t *o, uint32_t b, int j) {
    uint32_t bit = R(j) >> (b & 31) & 1;
    setf(m, CC_Z | CC_N | CC_V, (bit ? 0 : CC_Z) | ((b & 31) == 31 && bit ? CC_N : 0));
}
#define op_btst_ir op_btst_ir

/* ---- shifts: c is bit 0 for right shifts, bit 31 for left ---- */
static inline void shift_(mpe_t *m, int d, uint32_t x, uint32_t r, int left) {
    W(d, r);
    setf(m, CC_Z | CC_N | CC_C | CC_V, zn(r) | ((left ? x >> 31 : x & 1) ? CC_C : 0));
}
/* the SDK disassembler prints asl #4 as asl #$fffffffc: the operand is the
 * shift count negated, i.e. the >> amount (checked with llama) */
#define op_asl_ir(m, o, n, k)       shift_(m, k, R(k), lshv(R(k), (int32_t)(n)), 1)
#define op_asl_irr(m, o, n, i, k)   shift_(m, k, R(i), lshv(R(i), (int32_t)(n)), 1)
#define op_asr_ir(m, o, n, k)       shift_(m, k, R(k), ashv(R(k), (int)(n)), 0)
#define op_asr_irr(m, o, n, i, k)   shift_(m, k, R(i), ashv(R(i), (int)(n)), 0)
#define op_lsr_ir(m, o, n, k)       shift_(m, k, R(k), lshv(R(k), (int)(n)), 0)
#define op_lsr_irr(m, o, n, i, k)   shift_(m, k, R(i), lshv(R(i), (int)(n)), 0)
#define op_as_rrr(m, o, j, i, k)    shift_(m, k, R(i), ashv(R(i), sx6(R(j))), sx6(R(j)) < 0)
#define op_ls_rrr(m, o, j, i, k)    shift_(m, k, R(i), lshv(R(i), sx6(R(j))), sx6(R(j)) < 0)

static inline void op_bits_isr(mpe_t *m, const mpe_regs_t *o, uint32_t n, int s, int k) {
    uint32_t r = lshv(R(k), s) & ((n & 31) == 31 ? 0xFFFFFFFFu : (1u << ((n & 31) + 1)) - 1);
    W(k, r);
    setf(m, CC_Z | CC_N, zn(r));
}
#define op_bits_isr op_bits_isr
#define op_bits_iSr(m, o, n, j, k)  op_bits_isr(m, o, n, sx6(R(j)), k)
static inline void op_sat_irr(mpe_t *m, const mpe_regs_t *o, uint32_t n, int i, int k) {
    int32_t x = (int32_t)R(i);
    if (n >= 1 && n < 32) {
        int32_t hi = (int32_t)((1u << (n - 1)) - 1), lo = -hi - 1;
        x = x > hi ? hi : x < lo ? lo : x;
    }
    W(k, (uint32_t)x);
    setf(m, CC_Z | CC_N, zn((uint32_t)x));
}
#define op_sat_irr op_sat_irr
static inline void op_msb_rr(mpe_t *m, const mpe_regs_t *o, int i, int k) {
    uint32_t x = R(i), r = 0;
    if (x >> 31) x = ~x;
    while (x) { r++; x >>= 1; }
    W(k, r);
    setf(m, CC_Z, r ? 0 : CC_Z);
}
#define op_msb_rr op_msb_rr

/* ---- MUL ---- */
static inline void mul_(mpe_t *m, int d, uint32_t a, uint32_t b, int s) {
    int64_t p = (int64_t)(int32_t)a * (int32_t)b, v;
    if (s >= 0) v = s >= 64 ? p >> 63 : p >> s;
    else v = s <= -64 ? 0 : (int64_t)((uint64_t)p << -s);
    W(d, (uint32_t)v);
    setf(m, CC_MV, v != (int32_t)v ? CC_MV : 0);
}
#define op_mul_rr(m, o, i, k)           mul_(m, k, R(i), R(k), sx7(o->acshift))
#define op_mul_rrAr(m, o, i, j, a, k)   mul_(m, k, R(i), R(j), sx7(o->acshift))
#define op_mul_irAr(m, o, n, j, a, k)   mul_(m, k, n, R(j), sx7(o->acshift))
#define op_mul_rrsr(m, o, i, j, s, k)   mul_(m, k, R(i), R(j), s)
#define op_mul_irsr(m, o, n, j, s, k)   mul_(m, k, n, R(j), s)
#define op_mul_rrSr(m, o, i, j, q, k)   mul_(m, k, R(i), R(j), sx7(R(q)))
#define op_mul_irSr(m, o, n, j, q, k)   mul_(m, k, n, R(j), sx7(R(q)))
#define op_addm_rrr(m, o, i, j, k)      W(k, R(i) + R(j))
#define op_subm_rrr(m, o, i, j, k)      W(k, R(j) - R(i))

/* mul_sv Vi,Vk,>>svshift,Vk: four 16x16 products of the high halves */
static inline void op_mul_sv_vv(mpe_t *m, const mpe_regs_t *o, int i, int k) {
    static const int sh[4] = {16, 8, 0, 2};
    uint32_t p[4];
    for (int e = 0; e < 4; e++)
        p[e] = (uint32_t)((int32_t)(int16_t)(R(4 * i + e) >> 16) * (int16_t)(R(4 * k + e) >> 16)) << sh[o->svshift & 3];
    for (int e = 0; e < 4; e++) W(4 * k + e, p[e]);
}
#define op_mul_sv_vv op_mul_sv_vv
/* Small vector and pixel multiply shifts: the source's >>#16/24/32/30 print
 * as #0/8/16/14 (the assembler, measured), a left shift of 16 - p of the
 * 16x16 product. */
#define SV_SHL(p) (16 - (p))
/* dotp Vi,Vj,>>#m,Sk: sum of the four high-half products */
static inline void op_dotp_vvsr(mpe_t *m, const mpe_regs_t *o, int i, int j, int s, int k) {
    uint32_t sum = 0;
    for (int e = 0; e < 4; e++) sum += (uint32_t)((int32_t)(int16_t)(R(4 * i + e) >> 16) * (int16_t)(R(4 * j + e) >> 16));
    W(k, sum << SV_SHL(s));
}
/* mul_p Si,Vj,>>#m,Vk: the high half of Si times elements 0-2 of Vj */
static inline void op_mul_p_rvsv(mpe_t *m, const mpe_regs_t *o, int i, int j, int s, int k) {
    int32_t a = (int16_t)(R(i) >> 16);
    uint32_t p[3];
    for (int e = 0; e < 3; e++) p[e] = (uint32_t)(a * (int16_t)(R(4 * j + e) >> 16)) << SV_SHL(s);
    for (int e = 0; e < 3; e++) W(4 * k + e, p[e]);
}
#define op_mul_p_rvsv op_mul_p_rvsv
/* the other multiplier forms: a scalar or control register (ru, rv...)
 * times n elements of Vj, or Vi element by element; shift #m or svshift */
static inline void mulv_(mpe_t *m, const mpe_regs_t *o, const uint32_t *a, int as, int j, int shl, int k, int n) {
    uint32_t p[4];
    for (int e = 0; e < n; e++) p[e] = (uint32_t)((int32_t)(int16_t)(a[as * e] >> 16) * (int16_t)(R(4 * j + e) >> 16)) << shl;
    for (int e = 0; e < n; e++) W(4 * k + e, p[e]);
}
#define SVSHIFT_SHL(o) ((const int[4]){16, 8, 0, 2}[(o)->svshift & 3])
#define op_mul_sv_rvsv(m, o, i, j, s, k) mulv_(m, o, &R(i), 0, j, SV_SHL(s), k, 4)
#define op_mul_sv_vvsv(m, o, i, j, s, k) mulv_(m, o, &R(4 * (i)), 1, j, SV_SHL(s), k, 4)
#define op_mul_sv_kvsv(m, o, a, j, s, k) do { uint32_t x_ = mpe_rd32(m, o, a); mulv_(m, o, &x_, 0, j, SV_SHL(s), k, 4); } while (0)
#define op_mul_p_vvsv(m, o, i, j, s, k) mulv_(m, o, &R(4 * (i)), 1, j, SV_SHL(s), k, 3)
#define op_mul_p_kvsv(m, o, a, j, s, k)  do { uint32_t x_ = mpe_rd32(m, o, a); mulv_(m, o, &x_, 0, j, SV_SHL(s), k, 3); } while (0)
#define op_mul_p_rvVv(m, o, i, j, d, k)  mulv_(m, o, &R(i), 0, j, SVSHIFT_SHL(o), k, 3)
#define op_mul_sv_rvVv(m, o, i, j, d, k) mulv_(m, o, &R(i), 0, j, SVSHIFT_SHL(o), k, 4)
#define op_dotp_vvsr op_dotp_vvsr
/* add_sv Vi,Vk: Vk += Vi in the high halves */
static inline void op_add_sv_vv(mpe_t *m, const mpe_regs_t *o, int i, int k) {
    for (int e = 0; e < 4; e++) W(4 * k + e, (uint32_t)((R(4 * k + e) >> 16) + (R(4 * i + e) >> 16)) << 16);
}
#define op_add_sv_vv op_add_sv_vv
/* sub_sv Vi,Vk: Vk -= Vi in the high halves */
static inline void op_sub_sv_vv(mpe_t *m, const mpe_regs_t *o, int i, int k) {
    for (int e = 0; e < 4; e++) W(4 * k + e, (uint32_t)((R(4 * k + e) >> 16) - (R(4 * i + e) >> 16)) << 16);
}
#define op_sub_sv_vv op_sub_sv_vv
/* three-operand forms: Vk = Vi + Vj, Vk = Vj - Vi */
static inline void addsub_sv_(mpe_t *m, const mpe_regs_t *o, int i, int j, int k, int sub, int n) {
    uint32_t r[4];
    for (int e = 0; e < n; e++) r[e] = (uint32_t)(sub ? (R(4 * j + e) >> 16) - (R(4 * i + e) >> 16) : (R(4 * j + e) >> 16) + (R(4 * i + e) >> 16)) << 16;
    for (int e = 0; e < n; e++) W(4 * k + e, r[e]);
}
#define op_add_sv_vvv(m, o, i, j, k) addsub_sv_(m, o, i, j, k, 0, 4)
#define op_sub_sv_vvv(m, o, i, j, k) addsub_sv_(m, o, i, j, k, 1, 4)

/* ---- MEM ---- */
#define op_mv_s_ir(m, o, n, k)    W(k, n)
#define op_mv_s_rr(m, o, j, k)    W(k, R(j))
static inline void op_mv_v_vv(mpe_t *m, const mpe_regs_t *o, int j, int k) {
    for (int e = 0; e < 4; e++) W(4 * k + e, R(4 * j + e));
}
#define op_mv_v_vv op_mv_v_vv
#define op_ld_s_mr(m, o, a, k)    W(k, mpe_rd32(m, o, R(a) & ~3u))
#define op_ld_s_kr(m, o, a, k)    W(k, mpe_rd32(m, o, a))
#define op_ld_b_mr(m, o, a, k)    W(k, mpe_rd8(m, o, R(a)) << 24)
#define op_ld_w_kr(m, o, a, k)    W(k, mpe_rd16(m, o, (a) & ~1u) << 16)
#define op_ld_w_mr(m, o, a, k)    W(k, mpe_rd16(m, o, R(a) & ~1u) << 16)
#define op_st_s_rm(m, o, s, a)    mpe_wr32(m, R(a) & ~3u, R(s))
#define op_st_s_rk(m, o, s, a)    mpe_wr32(m, a, R(s))
#define op_st_s_ik(m, o, n, a)    mpe_wr32(m, a, n)

static inline void ld_v_(mpe_t *m, const mpe_regs_t *o, uint32_t a, int v) {
    a &= ~15u;
    for (int e = 0; e < 4; e++) W(4 * v + e, mpe_rd32(m, o, a + 4 * e));
}
static inline void st_v_(mpe_t *m, const mpe_regs_t *o, uint32_t a, int v) {
    a &= ~15u;
    for (int e = 0; e < 4; e++) mpe_wr32(m, a + 4 * e, R(4 * v + e));
}
static inline void ld_sv_(mpe_t *m, const mpe_regs_t *o, uint32_t a, int v) {
    a &= ~7u;
    for (int e = 0; e < 4; e++) W(4 * v + e, mpe_rd16(m, o, a + 2 * e) << 16);
}
static inline void st_sv_(mpe_t *m, const mpe_regs_t *o, uint32_t a, int v) {
    a &= ~7u;
    for (int e = 0; e < 4; e++) mpe_wr16(m, a + 2 * e, R(4 * v + e) >> 16);
}
#define op_ld_v_mv(m, o, a, v)    ld_v_(m, o, R(a), v)
#define op_ld_v_kv(m, o, a, v)    ld_v_(m, o, a, v)
#define op_st_v_vm(m, o, v, a)    st_v_(m, o, R(a), v)
#define op_ld_sv_kv(m, o, a, v)   ld_sv_(m, o, a, v)
#define op_st_sv_vk(m, o, v, a)   st_sv_(m, o, a, v)
#define op_st_v_vk(m, o, v, a)    st_v_(m, o, a, v)
#define op_ld_sv_mv(m, o, a, v)   ld_sv_(m, o, R(a), v)
#define op_st_sv_vm(m, o, v, a)   st_sv_(m, o, R(a), v)

/* push pre-decrements sp by 16, pop post-increments */
static inline void op_push_v(mpe_t *m, const mpe_regs_t *o, int v) {
    m->g.sp = o->sp - 16;
    st_v_(m, o, m->g.sp, v);
}
#define op_push_v op_push_v
static inline void op_pop_v(mpe_t *m, const mpe_regs_t *o, int v) {
    ld_v_(m, o, o->sp, v);
    m->g.sp = o->sp + 16;
}
#define op_pop_v op_pop_v
/* push r0,rcc,rzi2,rz: one vector of a scalar and three control registers */
static inline void op_push_rkkk(mpe_t *m, const mpe_regs_t *o, int r, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t sp = o->sp - 16;
    mpe_wr32(m, sp, R(r)); mpe_wr32(m, sp + 4, mpe_rd32(m, o, a));
    mpe_wr32(m, sp + 8, mpe_rd32(m, o, b)); mpe_wr32(m, sp + 12, mpe_rd32(m, o, c));
    m->g.sp = sp;
}
#define op_push_rkkk op_push_rkkk
/* push Vk,rz / pop Vk,rz: elements 0-2 of Vk and the control register a (rz) */
static inline void op_push_vk(mpe_t *m, const mpe_regs_t *o, int v, uint32_t a) {
    uint32_t sp = o->sp - 16;
    for (int e = 0; e < 3; e++) mpe_wr32(m, sp + 4 * e, R(4 * v + e));
    mpe_wr32(m, sp + 12, mpe_rd32(m, o, a));
    m->g.sp = sp;
}
#define op_push_vk op_push_vk
static inline void op_pop_vk(mpe_t *m, const mpe_regs_t *o, int v, uint32_t a) {
    uint32_t sp = o->sp;
    for (int e = 0; e < 3; e++) W(4 * v + e, mpe_rd32(m, o, sp + 4 * e));
    mpe_wr32(m, a, mpe_rd32(m, o, sp + 12));
    m->g.sp = sp + 16;
}
#define op_pop_vk op_pop_vk
static inline void op_pop_rkkk(mpe_t *m, const mpe_regs_t *o, int r, uint32_t a, uint32_t b, uint32_t c) {
    uint32_t sp = o->sp;
    W(r, mpe_rd32(m, o, sp)); mpe_wr32(m, a, mpe_rd32(m, o, sp + 4));
    mpe_wr32(m, b, mpe_rd32(m, o, sp + 8)); mpe_wr32(m, c, mpe_rd32(m, o, sp + 12));
    m->g.sp = sp + 16;
}
#define op_pop_rkkk op_pop_rkkk

/* ---- RCU ---- */
static inline void op_addr_ik(mpe_t *m, const mpe_regs_t *o, uint32_t n, uint32_t a) {
    switch (a) {
    case 0x20500200u: m->g.rx = o->rx + n; break;
    case 0x20500210u: m->g.ry = o->ry + n; break;
    case 0x20500250u: m->g.ru = o->ru + n; break;
    default:          m->g.rv = o->rv + n; break;
    }
}
#define op_addr_ik op_addr_ik
#define op_addr_rk(m, o, i, a) op_addr_ik(m, o, R(i), a)
/* mvr: write an index register (rx, ry, ru, rv) */
#define op_mvr_ik(m, o, n, a)     mpe_wr32(m, a, n)
#define op_mvr_rk(m, o, r, a)     mpe_wr32(m, a, R(r))
/* range rI: modmi if the integer part is below 0, modge if it is at or past
 * the range (xyrange/uvrange: x/u range in bits 25-16, y/v in bits 9-0) */
static inline void op_range_k(mpe_t *m, const mpe_regs_t *o, uint32_t a) {
    uint32_t idx = mpe_rd32(m, o, a), rng = mpe_rd32(m, o, (a & ~0x70u) == 0x20500200u ? 0x20500220u : 0x20500270u);
    int32_t i = (int32_t)idx >> 16, r = (int32_t)((a & 0x10) ? rng & 0x3FF : rng >> 16 & 0x3FF);
    m->g.cc = (o->cc & ~(uint32_t)(CC_MODGE | CC_MODMI)) | (i < 0 ? CC_MODMI : 0) | (i >= r ? CC_MODGE : 0);
}
#define op_range_k op_range_k
/* modulo rI: wrap the integer part of the index into [0, range), keeping the
 * fraction (the same range field range rI tests) */
static inline void op_modulo_k(mpe_t *m, const mpe_regs_t *o, uint32_t a) {
    uint32_t idx = mpe_rd32(m, o, a), rng = mpe_rd32(m, o, (a & ~0x70u) == 0x20500200u ? 0x20500220u : 0x20500270u);
    int32_t i = (int32_t)idx >> 16, r = (int32_t)((a & 0x10) ? rng & 0x3FF : rng >> 16 & 0x3FF);
    if (r) { i %= r; if (i < 0) i += r; }
    mpe_wr32(m, a, (uint32_t)i << 16 | (idx & 0xFFFFu));
}
#define op_modulo_k op_modulo_k
#define op_breakpoint_(m, o)      ((void)0)
#define op_halt_(m, o)            mpe_halt(m)
static inline void op_dec_rc0(mpe_t *m, const mpe_regs_t *o) {
    m->g.rc0 = o->rc0 ? o->rc0 - 1 : 0;
    setf(m, CC_C0Z, m->g.rc0 ? 0 : CC_C0Z);
}
#define op_dec_rc0 op_dec_rc0
static inline void op_dec_rc1(mpe_t *m, const mpe_regs_t *o) {
    m->g.rc1 = o->rc1 ? o->rc1 - 1 : 0;
    setf(m, CC_C1Z, m->g.rc1 ? 0 : CC_C1Z);
}
#define op_dec_rc1 op_dec_rc1
#define op_dec_(m, o)             ((void)0)   /* dec with no counter selected */

#include "mpe_pixel.h"

#endif
