/* test_image - container parsing against hand-built fixtures (no game data).
 * Builds a 2-section MPE COFF, wraps it the way retail discs do, packs it in
 * a NUONROM-DISK and in a minimal ISO9660 image, and checks every path. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "image.h"

static void put32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = (uint8_t)v; }
static void put16(uint8_t *p, uint16_t v) { p[0] = v >> 8; p[1] = (uint8_t)v; }
static void le32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static size_t make_coff(uint8_t *c) {
    memset(c, 0, 256);
    put16(c, 0x0120); put16(c + 2, 2); put16(c + 16, 4); put16(c + 18, 0x4006);
    put32(c + 20, 0x80010000);                                  /* entry */
    uint8_t *s = c + 24;
    memcpy(s, "sysram", 6); put32(s + 8, 0x80010000); put32(s + 12, 0x80010000);
    put32(s + 16, 4); put32(s + 20, 24 + 88); put32(s + 40, 0x20);
    s += 44;
    memcpy(s, "comm", 4); put32(s + 12, 0x80000000);             /* bss-like, no data */
    put32(c + 112, 0x81008100);                                  /* two packet-ending nops */
    return 116;
}

int main(void) {
    uint8_t coff[256], wrapped[0x470 + 256], cd[0x100 + 0x470 + 256];
    char err[128];
    nuon_image_t img;
    size_t n = make_coff(coff);

    assert(nuon_parse(coff, n, &img, err, sizeof err) == 0);
    assert(!img.wrapped && img.entry == 0x80010000 && img.nsects == 2);
    assert(strcmp(img.sect[0].name, "sysram") == 0 && img.sect[0].size == 4);
    assert(strcmp(img.sect[1].name, "comm") == 0 && img.sect[1].file_off == 0);

    memset(wrapped, 0, sizeof wrapped);
    memcpy(wrapped, "Bles", 4); put32(wrapped + 0x50, 0x470);
    memcpy(wrapped + 0x470, coff, n);
    assert(nuon_parse(wrapped, 0x470 + n, &img, err, sizeof err) == 0);
    assert(img.wrapped && img.wrap_size == 0x470 && img.coff_size == n);

    put32(wrapped + 0x50, 0x10000);                              /* bad offset */
    assert(nuon_parse(wrapped, 0x470 + n, &img, err, sizeof err) != 0);
    assert(nuon_parse((const uint8_t *)"junkjunkjunkjunkjunkjunk", 24, &img, err, sizeof err) != 0);

    memset(cd, 0, sizeof cd);
    memcpy(cd, "NUONROM-DISK", 12); put32(cd + 0x10, 8); put32(cd + 0x14, 1);
    strcpy((char *)cd + 0x20, "nuon.run"); put32(cd + 0x30, 0x100); put32(cd + 0x34, (uint32_t)n);
    memcpy(cd + 0x100, coff, n);
    uint32_t o, s;
    assert(nuoncd_find(cd, sizeof cd, "nuon.run", &o, &s) == 0 && o == 0x100 && s == n);
    assert(nuoncd_find(cd, sizeof cd, "nope", &o, &s) != 0);

    /* ISO: PVD at sector 16, root dir at 18 -> NUON dir at 19 -> NUON.RUN;1 at 20 */
    static uint8_t iso[21 * 2048];
    memset(iso, 0, sizeof iso);
    uint8_t *pvd = iso + 16 * 2048;
    pvd[0] = 1; memcpy(pvd + 1, "CD001", 5);
    le32(pvd + 156 + 2, 18); le32(pvd + 156 + 10, 2048);
    uint8_t *r = iso + 18 * 2048;
    r[0] = 33 + 4 + 1; le32(r + 2, 19); le32(r + 10, 2048); r[32] = 4; memcpy(r + 33, "NUON", 4);
    r = iso + 19 * 2048;
    r[0] = 33 + 10 + 1; le32(r + 2, 20); le32(r + 10, (uint32_t)n); r[32] = 10; memcpy(r + 33, "NUON.RUN;1", 10);
    memcpy(iso + 20 * 2048, coff, n);
    FILE *f = tmpfile();
    assert(f && fwrite(iso, 1, sizeof iso, f) == sizeof iso);
    uint64_t off; uint32_t sz;
    assert(iso_find(f, "NUON/NUON.RUN", &off, &sz) == 0 && off == 20 * 2048 && sz == n);
    assert(iso_find(f, "nuon/nuon.run", &off, &sz) == 0);
    assert(iso_find(f, "NUON/MISSING", &off, &sz) != 0);
    fclose(f);

    printf("test_image: all checks passed\n");
    return 0;
}
