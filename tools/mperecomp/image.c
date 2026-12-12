/* image.c - see image.h and docs/FORMATS.md. */
#include "image.h"
#include <string.h>
#include <ctype.h>

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[3] << 24 | p[2] << 16 | p[1] << 8 | p[0]; }

#define FAIL(...) do { snprintf(err, errlen, __VA_ARGS__); return -1; } while (0)

int nuon_parse(const uint8_t *buf, size_t len, nuon_image_t *img, char *err, size_t errlen) {
    memset(img, 0, sizeof *img);
    /* Retail wrapper: "Bles", then the COFF offset as a big-endian word at
     * 0x50 (0x470 on every disc measured: header + 1 KiB signature block). */
    if (len >= 0x54 && memcmp(buf, BLES_MAGIC, 4) == 0) {
        uint32_t off = be32(buf + 0x50);
        if (off >= len) FAIL("Bles wrapper points past end of file (0x%x)", off);
        img->wrapped = 1;
        img->wrap_size = off;
        buf += off; len -= off;
    }
    if (len < 20 || be16(buf) != COFF_MAGIC_MPE) FAIL("not an MPE COFF (magic 0x%04x)", len >= 2 ? be16(buf) : 0);
    int nsects = be16(buf + 2);
    uint16_t opthdr = be16(buf + 16);
    img->flags = be16(buf + 18);
    if (opthdr >= 4) img->entry = be32(buf + 20);
    if (nsects > NUON_MAX_SECTS) FAIL("too many sections (%d)", nsects);
    /* Section headers are 44 bytes: the usual 40-byte layout but with
     * 32-bit reloc/lineno counts. */
    size_t sh = 20 + opthdr;
    if (sh + (size_t)nsects * 44 > len) FAIL("section table truncated");
    for (int i = 0; i < nsects; i++, sh += 44) {
        coff_sect_t *s = &img->sect[i];
        memcpy(s->name, buf + sh, 8);
        s->paddr = be32(buf + sh + 8);
        s->vaddr = be32(buf + sh + 12);
        s->size = be32(buf + sh + 16);
        s->file_off = be32(buf + sh + 20);
        s->flags = be32(buf + sh + 40);
        if (s->file_off && (uint64_t)s->file_off + s->size > len) FAIL("section %s runs past end of file", s->name);
    }
    img->nsects = nsects;
    img->coff = buf;
    img->coff_size = len;
    return 0;
}

int nuoncd_find(const uint8_t *buf, size_t len, const char *name, uint32_t *off, uint32_t *size) {
    if (len < 0x20 || memcmp(buf, "NUONROM-DISK", 12) != 0) return -1;
    uint32_t count = be32(buf + 0x14);
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *e = buf + 0x20 + i * 0x20;   /* name[16], off, size, type, pad */
        if (e + 0x20 > buf + len) return -1;
        if (strncmp((const char *)e, name, 16) == 0) {
            *off = be32(e + 16); *size = be32(e + 20);
            return (uint64_t)*off + *size <= len ? 0 : -1;
        }
    }
    return -1;
}

static int read_at(FILE *f, uint64_t off, void *dst, size_t n) {
    return _fseeki64(f, (long long)off, SEEK_SET) == 0 && fread(dst, 1, n, f) == n ? 0 : -1;
}

/* Compare an ISO name ("NUON.RUN;1") against a path component, ignoring
 * case and the ";version" suffix. */
static int iso_name_eq(const uint8_t *n, int nlen, const char *want, size_t wlen) {
    for (int i = 0; i < nlen; i++) if (n[i] == ';') { nlen = i; break; }
    if (nlen > 0 && n[nlen - 1] == '.') nlen--;
    if ((size_t)nlen != wlen) return 0;
    for (int i = 0; i < nlen; i++) if (toupper(n[i]) != toupper((unsigned char)want[i])) return 0;
    return 1;
}

int iso_find(FILE *f, const char *path, uint64_t *off, uint32_t *size) {
    uint8_t pvd[2048];
    if (read_at(f, 16 * 2048, pvd, sizeof pvd) || pvd[0] != 1 || memcmp(pvd + 1, "CD001", 5)) return -1;
    uint32_t lba = le32(pvd + 156 + 2), len = le32(pvd + 156 + 10);
    while (*path) {
        const char *slash = strchr(path, '/');
        size_t wlen = slash ? (size_t)(slash - path) : strlen(path);
        int found = 0;
        uint8_t sec[2048];
        for (uint32_t pos = 0; pos < len && !found; pos += 2048) {
            if (read_at(f, (uint64_t)lba * 2048 + pos, sec, sizeof sec)) return -1;
            for (int i = 0; i < 2048 && sec[i];) {
                const uint8_t *r = sec + i;
                if (iso_name_eq(r + 33, r[32], path, wlen)) {
                    lba = le32(r + 2); len = le32(r + 10); found = 1; break;
                }
                i += r[0];
            }
        }
        if (!found) return -1;
        path += wlen + (slash ? 1 : 0);
    }
    *off = (uint64_t)lba * 2048; *size = len;
    return 0;
}
