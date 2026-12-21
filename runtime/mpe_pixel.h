/* mpe_pixel.h - pixel loads and stores (ld_p, ld_pz, st_p, st_pz, add_p).
 *
 * From the architecture manual, "Pixel Data Types" and "Bilinear addressing".
 * A pixel in a vector register holds Y, Cr, Cb in elements 0-2 as 2.30 fixed
 * point (an 8-bit field sits in bits 29-22), and Z or control in element 3.
 * With chroma normalisation (chnorm) loads subtract 128 from chroma and
 * sign-extend it, and stores add 128; without it chroma loads as is.
 * Included by mpe_ops.h; uses its R() and W().
 */
#ifndef MPE_PIXEL_H
#define MPE_PIXEL_H

/* field of `bits` bits -> element */
static inline uint32_t px_in(uint32_t f, int bits, int chroma, int chnorm) {
    uint32_t e = f << (30 - bits);
    if (chroma && chnorm)                     /* minus 128, then sign extension (only then) */
        e = (uint32_t)((int32_t)((e - 0x20000000u) << 2) >> 2);
    return e;
}
/* element -> field, saturated */
static inline uint32_t px_out(uint32_t e, int bits, int chroma, int chnorm) {
    int32_t v = (int32_t)e >> (30 - bits), hi = (1 << bits) - 1, lo = 0;
    if (chroma) { hi = (1 << (bits - 1)) - 1; lo = -(1 << (bits - 1)); }
    v = v < lo ? lo : v > hi ? hi : v;
    if (chroma && chnorm) v += 1 << (bits - 1);
    return (uint32_t)v & ((1u << bits) - 1);
}

/* address formed by (xy) or (uv); *ctl gets xyctl/uvctl, with bit 31 set
 * for the odd (low-nibble) pixel of a 4-bit pair */
static inline uint32_t px_bilinear(mpe_t *m, const mpe_regs_t *o, int uv, uint32_t *ctl) {
    uint32_t rx = uv ? o->ru : o->rx, ry = uv ? o->rv : o->ry;
    uint32_t base = mpe_rd32(m, o, uv ? 0x20500280u : 0x20500230u);
    uint32_t c = *ctl = mpe_rd32(m, o, uv ? 0x20500290u : 0x20500240u);
    int mip = c >> 24 & 7, xt = c >> 16 & 15, yt = c >> 12 & 15, type = c >> 20 & 15;
    if (xt) rx &= 0xFFFFFFFFu >> xt;      /* tile: the top bits are forced to zero */
    if (yt) ry &= 0xFFFFFFFFu >> yt;
    uint32_t x = rx >> (16 + mip), y = ry >> (16 + mip), w = (c & 0x7FF) >> mip;
    uint32_t i = y * w + x;
    switch (type) {
    case 1: *ctl = (c & 0x7FFFFFFFu) | (i & 1) << 31; return base + i / 2;
    case 3: return base + i;
    case 2: return base + i * 2;
    case 6: return base + i * 8;
    default: return base + i * 4;
    }
}

/* type 1: the even pixel is the high nibble */
static inline void px_load(mpe_t *m, const mpe_regs_t *o, uint32_t a, uint32_t ctl, int v, int z) {
    int type = ctl >> 20 & 15, cn = ctl >> 28 & 1;
    uint32_t p, e3 = R(4 * v + 3);
    switch (type) {
    case 1: case 3: {
        uint32_t clut = mpe_rd32(m, o, 0x205002b0u);
        uint32_t idx = type == 3 ? mpe_rd8(m, o, a) : mpe_rd8(m, o, a) >> (ctl >> 31 ? 0 : 4) & 15;
        W(4 * v, (clut & (type == 3 ? ~0x3FFu : ~0x3Fu)) | idx << 2);
        W(4 * v + 1, 0); W(4 * v + 2, 0);
        return;
    }
    case 2: p = mpe_rd16(m, o, a & ~1u) << 16; goto p16;
    case 5: p = mpe_rd32(m, o, a & ~3u);
        if (z) e3 = p << 16;
    p16:
        W(4 * v, px_in(p >> 26 & 63, 6, 0, cn));
        W(4 * v + 1, px_in(p >> 21 & 31, 5, 1, cn));
        W(4 * v + 2, px_in(p >> 16 & 31, 5, 1, cn));
        break;
    case 6: p = mpe_rd32(m, o, a & ~7u);
        if (z) e3 = mpe_rd32(m, o, (a & ~7u) + 4);
        goto p32;
    default: p = mpe_rd32(m, o, a & ~3u);
        if (z) e3 = px_in(p & 0xFF, 8, 0, 0);
    p32:
        W(4 * v, px_in(p >> 24, 8, 0, cn));
        W(4 * v + 1, px_in(p >> 16 & 0xFF, 8, 1, cn));
        W(4 * v + 2, px_in(p >> 8 & 0xFF, 8, 1, cn));
        break;
    }
    W(4 * v + 3, e3);
}

static inline void px_store(mpe_t *m, const mpe_regs_t *o, uint32_t a, uint32_t ctl, int v, int z) {
    int type = ctl >> 20 & 15, cn = ctl >> 28 & 1;
    uint32_t y = R(4 * v), cr = R(4 * v + 1), cb = R(4 * v + 2), e3 = R(4 * v + 3);
    switch (type) {
    case 2: case 5: {
        uint32_t p = px_out(y, 6, 0, cn) << 10 | px_out(cr, 5, 1, cn) << 5 | px_out(cb, 5, 1, cn);
        if (type == 2) mpe_wr16(m, a & ~1u, p);
        else mpe_wr32(m, a & ~3u, p << 16 | (z ? e3 >> 16 : mpe_rd32(m, o, a & ~3u) & 0xFFFF));
        return;
    }
    case 6:
        mpe_wr32(m, a & ~7u, px_out(y, 8, 0, cn) << 24 | px_out(cr, 8, 1, cn) << 16 | px_out(cb, 8, 1, cn) << 8);
        if (z) mpe_wr32(m, (a & ~7u) + 4, e3);
        return;
    default: {
        uint32_t ctrl = z ? px_out(e3, 8, 0, 0) : mpe_rd32(m, o, a & ~3u) & 0xFF;
        mpe_wr32(m, a & ~3u, px_out(y, 8, 0, cn) << 24 | px_out(cr, 8, 1, cn) << 16 | px_out(cb, 8, 1, cn) << 8 | ctrl);
        return;
    }
    }
}

static inline uint32_t px_lin(mpe_t *m, const mpe_regs_t *o) { return mpe_rd32(m, o, 0x205002a0u); }   /* linpixctl */

#define PX_BI_(fn, uv, v, z) do { uint32_t c_; uint32_t a_ = px_bilinear(m, o, uv, &c_); fn(m, o, a_, c_, v, z); } while (0)
#define op_ld_p_Xv(m, o, d, v)    PX_BI_(px_load, 0, v, 0)
#define op_ld_p_Uv(m, o, d, v)    PX_BI_(px_load, 1, v, 0)
#define op_ld_pz_Xv(m, o, d, v)   PX_BI_(px_load, 0, v, 1)
#define op_ld_pz_Uv(m, o, d, v)   PX_BI_(px_load, 1, v, 1)
#define op_st_p_vX(m, o, v, d)    PX_BI_(px_store, 0, v, 0)
#define op_st_p_vU(m, o, v, d)    PX_BI_(px_store, 1, v, 0)
#define op_st_pz_vX(m, o, v, d)   PX_BI_(px_store, 0, v, 1)
#define op_st_pz_vU(m, o, v, d)   PX_BI_(px_store, 1, v, 1)
#define op_ld_p_kv(m, o, a, v)    px_load(m, o, a, px_lin(m, o), v, 0)
#define op_ld_p_mv(m, o, r, v)    px_load(m, o, R(r), px_lin(m, o), v, 0)
#define op_ld_pz_kv(m, o, a, v)   px_load(m, o, a, px_lin(m, o), v, 1)
#define op_ld_pz_mv(m, o, r, v)   px_load(m, o, R(r), px_lin(m, o), v, 1)
#define op_st_p_vk(m, o, v, a)    px_store(m, o, a, px_lin(m, o), v, 0)
#define op_st_p_vm(m, o, v, r)    px_store(m, o, R(r), px_lin(m, o), v, 0)
/* scalar and small-vector moves through (xy)/(uv) */
static inline uint32_t bi_addr(mpe_t *m, const mpe_regs_t *o, int uv) { uint32_t c; return px_bilinear(m, o, uv, &c); }
#define op_ld_b_Xr(m, o, d, k)    W(k, mpe_rd8(m, o, bi_addr(m, o, 0)) << 24)
#define op_ld_b_Ur(m, o, d, k)    W(k, mpe_rd8(m, o, bi_addr(m, o, 1)) << 24)
#define op_ld_w_Xr(m, o, d, k)    W(k, mpe_rd16(m, o, bi_addr(m, o, 0) & ~1u) << 16)
#define op_ld_w_Ur(m, o, d, k)    W(k, mpe_rd16(m, o, bi_addr(m, o, 1) & ~1u) << 16)
#define op_ld_s_Xr(m, o, d, k)    W(k, mpe_rd32(m, o, bi_addr(m, o, 0) & ~3u))
#define op_ld_s_Ur(m, o, d, k)    W(k, mpe_rd32(m, o, bi_addr(m, o, 1) & ~3u))
#define op_st_s_rX(m, o, s, d)    mpe_wr32(m, bi_addr(m, o, 0) & ~3u, R(s))
#define op_st_s_rU(m, o, s, d)    mpe_wr32(m, bi_addr(m, o, 1) & ~3u, R(s))
#define op_ld_sv_Xv(m, o, d, v)   ld_sv_(m, o, bi_addr(m, o, 0), v)
#define op_ld_sv_Uv(m, o, d, v)   ld_sv_(m, o, bi_addr(m, o, 1), v)
#define op_st_sv_vX(m, o, v, d)   st_sv_(m, o, bi_addr(m, o, 0), v)
#define op_st_sv_vU(m, o, v, d)   st_sv_(m, o, bi_addr(m, o, 1), v)
#define op_st_pz_vk(m, o, v, a)   px_store(m, o, a, px_lin(m, o), v, 1)
#define op_st_pz_vm(m, o, v, r)   px_store(m, o, R(r), px_lin(m, o), v, 1)

/* add_p Vi,Vj,Vk: the three pixel elements; element 3 is left alone */
static inline void op_add_p_vvv(mpe_t *m, const mpe_regs_t *o, int i, int j, int k) {
    for (int e = 0; e < 3; e++) W(4 * k + e, R(4 * i + e) + R(4 * j + e));
}
#define op_add_p_vvv op_add_p_vvv
/* sub_p Vi,Vj,Vk: Vk = Vj - Vi, the three pixel elements */
static inline void op_sub_p_vvv(mpe_t *m, const mpe_regs_t *o, int i, int j, int k) {
    for (int e = 0; e < 3; e++) W(4 * k + e, R(4 * j + e) - R(4 * i + e));
}
#define op_sub_p_vvv op_sub_p_vvv

#endif
