/* mpe_main.c - run a recompiled MPE program: load its COFF sections into
 * memory and call the entry point. */
#include "mpe_rt.h"
#include "../tools/mperecomp/image.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <program.cof>\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", argv[1]); return 1; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = malloc(n);
    if (!buf || fread(buf, 1, n, f) != (size_t)n) { fprintf(stderr, "cannot read %s\n", argv[1]); return 1; }
    fclose(f);
    nuon_image_t img; char err[128];
    if (nuon_parse(buf, n, &img, err, sizeof err)) { fprintf(stderr, "%s: %s\n", argv[1], err); return 1; }
    static mpe_t m;
    if (mpe_init(&m)) { fprintf(stderr, "out of memory\n"); return 1; }
    for (int i = 0; i < img.nsects; i++)
        if (img.sect[i].file_off && mpe_load(&m, img.sect[i].vaddr, img.coff + img.sect[i].file_off, img.sect[i].size))
            fprintf(stderr, "section %s at 0x%08x does not fit in memory\n", img.sect[i].name, img.sect[i].vaddr);
    mpe_call(&m, mpe_entry);
    fprintf(stderr, "mpe: entry returned after %llu calls\n", (unsigned long long)m.calls);
    mpe_free(&m);
    return 0;
}
