/* mperecomp - NUON (VM Labs MPE) static-recompiler driver.
 *
 * Subcommands:
 *   info    <disc.iso | NUON.CD | nuon.run | app.cof>   describe the executable
 *   extract <disc.iso | NUON.CD | nuon.run> <out.cof>    write the bare MPE COFF
 *
 * Phase 1: containers. The MPE decoder (dis) and C emitter (emit) follow;
 * see ROADMAP.md.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "image.h"

static uint8_t *read_range(FILE *f, uint64_t off, size_t n) {
    uint8_t *b = malloc(n ? n : 1);
    if (b && (_fseeki64(f, (long long)off, SEEK_SET) || fread(b, 1, n, f) != n)) { free(b); b = NULL; }
    return b;
}

/* Load the executable from any supported container: ISO -> NUON/NUON.RUN,
 * NUONROM-DISK -> nuon.run entry, else the file itself. */
static uint8_t *load_exe(const char *path, size_t *len, const char **from) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint64_t off = 0; uint32_t sz32;
    uint8_t *buf = NULL;
    if (iso_find(f, "NUON/NUON.RUN", &off, &sz32) == 0) {
        *from = "ISO9660 NUON/NUON.RUN"; *len = sz32;
        buf = read_range(f, off, sz32);
    } else {
        _fseeki64(f, 0, SEEK_END);
        long long n = _ftelli64(f);
        buf = read_range(f, 0, (size_t)n);
        *len = (size_t)n; *from = "file";
        uint32_t o, s;
        if (buf && nuoncd_find(buf, *len, "nuon.run", &o, &s) == 0) {
            memmove(buf, buf + o, s); *len = s; *from = "NUONROM-DISK nuon.run";
        }
    }
    fclose(f);
    return buf;
}

static int usage(void) {
    fprintf(stderr, "usage: mperecomp info <disc.iso|NUON.CD|nuon.run|app.cof>\n"
                    "       mperecomp extract <disc.iso|NUON.CD|nuon.run> <out.cof>\n");
    return 2;
}

int main(int argc, char **argv) {
    if (argc < 3) return usage();
    size_t len; const char *from;
    uint8_t *buf = load_exe(argv[2], &len, &from);
    if (!buf) { fprintf(stderr, "mperecomp: cannot read %s\n", argv[2]); return 1; }
    nuon_image_t img; char err[128];
    if (nuon_parse(buf, len, &img, err, sizeof err)) { fprintf(stderr, "mperecomp: %s: %s\n", argv[2], err); return 1; }

    if (strcmp(argv[1], "info") == 0) {
        printf("source      : %s\n", from);
        printf("wrapper     : %s", img.wrapped ? "Bles (retail, signed)" : "none");
        if (img.wrapped) printf(", %u bytes", img.wrap_size);
        printf("\nCOFF        : %zu bytes, flags 0x%04x\nentry       : 0x%08x\n", img.coff_size, img.flags, img.entry);
        printf("sections    :\n");
        for (int i = 0; i < img.nsects; i++)
            printf("  %-8s vaddr 0x%08x size 0x%08x%s\n", img.sect[i].name, img.sect[i].vaddr,
                   img.sect[i].size, img.sect[i].file_off ? "" : " (no file data)");
        return 0;
    }
    if (strcmp(argv[1], "extract") == 0 && argc >= 4) {
        FILE *o = fopen(argv[3], "wb");
        if (!o || fwrite(img.coff, 1, img.coff_size, o) != img.coff_size) { fprintf(stderr, "mperecomp: cannot write %s\n", argv[3]); return 1; }
        fclose(o);
        printf("wrote %s (%zu bytes, entry 0x%08x)\n", argv[3], img.coff_size, img.entry);
        return 0;
    }
    return usage();
}
