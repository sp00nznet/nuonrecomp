/* mpe_main.c - run a recompiled MPE program.
 *
 *   <target> <disc.iso>      load NUON/NUON.RUN from the disc; MediaRead reads the disc
 *   <target> <program.cof>   load a bare program (no disc reads)
 */
#include "mpe_rt.h"
#include "../tools/mperecomp/image.h"
#include <stdio.h>
#include <stdlib.h>

void mpe_bios_set_disc(FILE *f);

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <disc.iso | program.cof>\n", argv[0]); return 2; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", argv[1]); return 1; }
    uint64_t off = 0; uint32_t size;
    int iso = iso_find(f, "NUON/NUON.RUN", &off, &size) == 0;
    if (!iso) { _fseeki64(f, 0, SEEK_END); size = (uint32_t)_ftelli64(f); }
    uint8_t *buf = malloc(size);
    if (!buf || _fseeki64(f, (long long)off, SEEK_SET) || fread(buf, 1, size, f) != size) {
        fprintf(stderr, "cannot read %s\n", argv[1]); return 1;
    }
    nuon_image_t img; char err[128];
    if (nuon_parse(buf, size, &img, err, sizeof err)) { fprintf(stderr, "%s: %s\n", argv[1], err); return 1; }
    static mpe_t m;
    /* the program runs on MPE 3, the one with caches */
    if (mpe_init(&m, 3)) { fprintf(stderr, "out of memory\n"); return 1; }
    /* paddr is where a section sits in memory; an overlay (vaddr != paddr)
     * is copied from there to its MPE by the program itself */
    for (int i = 0; i < img.nsects; i++)
        if (img.sect[i].file_off && mpe_load(&m, img.sect[i].paddr, img.coff + img.sect[i].file_off, img.sect[i].size))
            fprintf(stderr, "section %s at 0x%08x does not fit in memory\n", img.sect[i].name, img.sect[i].paddr);
    if (iso) mpe_bios_set_disc(f); else fclose(f);
    mpe_start_clock();
    mpe_call(&m, mpe_units[0].entry);
    mpe_trampoline(&m);
    fprintf(stderr, "mpe: entry returned after %llu calls\n", (unsigned long long)m.calls);
    mpe_free(&m);
    return 0;
}
