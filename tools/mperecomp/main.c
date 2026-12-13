#include <ctype.h>
/* mperecomp - NUON (VM Labs MPE) static-recompiler driver.
 *
 * Subcommands:
 *   info    <disc.iso | NUON.CD | nuon.run | app.cof>   describe the executable
 *   extract <disc.iso | NUON.CD | nuon.run> <out.cof>    write the bare MPE COFF
 *   dis     <file> [addr] [bytes] [--each]              disassemble, in the SDK
 *                                                       disassembler's layout;
 *                                                       --each: the packet at every
 *                                                       halfword (conformance corpus)
 *
 * The C emitter (emit) follows; see ROADMAP.md.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "image.h"
#include "mpe_decode.h"
#include "flow.h"
#include "emit.h"

#define MPE_EMIT_FILES 16      /* nuon_recomp() in CMakeLists.txt lists the same count */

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
                    "       mperecomp extract <disc.iso|NUON.CD|nuon.run> <out.cof>\n"
                    "       mperecomp dis <file> [addr] [bytes] [--each]\n"
                    "       mperecomp funcs <file> [--list]\n"
                    "       mperecomp emit <file> <outdir> [--blob name:src:size:vaddr:entry]... [--blobtab name:table:count:vaddr]...\n");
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
            printf("  %-8s vaddr 0x%08x paddr 0x%08x size 0x%08x flags 0x%x%s\n", img.sect[i].name, img.sect[i].vaddr, img.sect[i].paddr,
                   img.sect[i].size, img.sect[i].flags, img.sect[i].file_off ? "" : " (no file data)");
        return 0;
    }
    if (strcmp(argv[1], "extract") == 0 && argc >= 4) {
        FILE *o = fopen(argv[3], "wb");
        if (!o || fwrite(img.coff, 1, img.coff_size, o) != img.coff_size) { fprintf(stderr, "mperecomp: cannot write %s\n", argv[3]); return 1; }
        fclose(o);
        printf("wrote %s (%zu bytes, entry 0x%08x)\n", argv[3], img.coff_size, img.entry);
        return 0;
    }
    if (strcmp(argv[1], "funcs") == 0) {
        mpe_flow_t f;
        mpe_flow(&img, img.entry, &f);
        if (argc >= 4 && strcmp(argv[3], "--list") == 0)
            for (int i = 0; i < f.nfuncs; i++) printf("%08x\n", f.funcs[i]);
        printf("%d functions, %u of %u bytes reached as code (%.1f%%), %d unresolved indirect, %d calls outside the image\n",
               f.nfuncs, f.code_bytes, f.sect_bytes, 100.0 * f.code_bytes / (f.sect_bytes ? f.sect_bytes : 1), f.indirect, f.outside);
        mpe_flow_free(&f);
        return 0;
    }
    if (strcmp(argv[1], "emit") == 0 && argc >= 4) {
        /* --blob name:src:size:vaddr:entry  code the program copies to an MPE
         * --blobtab name:table:count:vaddr  count (src, size) pairs at table,
         *   each copied to vaddr and entered there (repeated pairs count once) */
        enum { MAXU = 1024 };
        static mpe_unit_in_t u[MAXU]; static char names[MAXU][40];
        static uint32_t *seeds[MAXU]; static int nseeds[MAXU], grew[MAXU];
        u[0] = (mpe_unit_in_t){"program", "", img};
        int nu = 1;
        /* A code section linked to run somewhere other than where it is
         * stored (vaddr != paddr) is MPE overlay code the program copies
         * out itself: give it its own unit, and keep it out of the program's. */
        for (int s = 0; s < img.nsects; s++) {
            const coff_sect_t *c = &img.sect[s];
            if (!c->file_off || c->vaddr == c->paddr) continue;
            u[0].img.sect[s].file_off = 0;
            if (!(c->flags & 0x20) || nu == MAXU) continue;
            mpe_unit_in_t *bu = &u[nu];
            snprintf(names[nu], sizeof names[0], "%.8s", c->name);
            for (char *q = names[nu]; *q; q++) if (!isalnum((unsigned char)*q)) *q = '_';
            bu->name = names[nu]; bu->prefix = strcat(strcpy(malloc(48), names[nu]), "_");
            bu->src = c->paddr; bu->size = c->size;
            bu->img = img; bu->img.nsects = 1; bu->img.entry = c->vaddr; bu->img.sect[0] = *c;
            nu++;
        }
        for (int i = 4; i + 1 < argc; i += 2) {
            char nm[32]; unsigned a, b, c, d, e;
            uint32_t list[2 * MAXU]; int nl = 0;
            if (!strcmp(argv[i], "--blob")) {
                if (sscanf(argv[i + 1], "%31[^:]:%x:%x:%x:%x", nm, &a, &b, &c, &d) != 5) {
                    fprintf(stderr, "mperecomp: --blob wants name:src:size:vaddr:entry (hex)\n");
                    return 1;
                }
                list[0] = a; list[1] = b; nl = 1; e = d;
            } else if (!strcmp(argv[i], "--blobtab")) {
                if (sscanf(argv[i + 1], "%31[^:]:%x:%x:%x", nm, &a, &b, &c) != 4) {
                    fprintf(stderr, "mperecomp: --blobtab wants name:table:count:vaddr (hex)\n");
                    return 1;
                }
                int s = mpe_sect_of(&img, a);
                if (s < 0 || !img.sect[s].file_off || a - img.sect[s].vaddr + b * 8 > img.sect[s].size) {
                    fprintf(stderr, "mperecomp: blob table %s at %08x is not inside the program\n", nm, a);
                    return 1;
                }
                const uint8_t *t = img.coff + img.sect[s].file_off + (a - img.sect[s].vaddr);
                for (unsigned x = 0; x < b && nl < MAXU; x++) {
                    uint32_t sx = (uint32_t)t[8*x] << 24 | t[8*x+1] << 16 | t[8*x+2] << 8 | t[8*x+3];
                    uint32_t zx = (uint32_t)t[8*x+4] << 24 | t[8*x+5] << 16 | t[8*x+6] << 8 | t[8*x+7];
                    int seen = 0;
                    for (int y = 0; y < nl; y++) seen |= list[2*y] == sx;
                    if (!seen) { list[2*nl] = sx; list[2*nl+1] = zx; nl++; }
                }
                e = c;
            } else continue;
            for (int x = 0; x < nl; x++) {
                uint32_t src = list[2*x], size = list[2*x+1];
                if (nu == MAXU) { fprintf(stderr, "mperecomp: more than %d blobs\n", MAXU - 1); return 1; }
                int s = mpe_sect_of(&img, src);
                if (s < 0 || src - img.sect[s].vaddr + size > img.sect[s].size) {
                    fprintf(stderr, "mperecomp: blob %s at %08x+%x is not inside the program\n", nm, src, size);
                    return 1;
                }
                if (nl == 1 && !strcmp(argv[i], "--blob")) snprintf(names[nu], sizeof names[0], "%s", nm);
                else snprintf(names[nu], sizeof names[0], "%s_%d", nm, x);
                mpe_unit_in_t *bu = &u[nu];
                bu->name = names[nu]; bu->prefix = strcat(strcpy(malloc(48), names[nu]), "_");
                bu->src = src; bu->size = size;
                bu->img = img;
                bu->img.nsects = 1; bu->img.entry = e;
                bu->img.sect[0] = img.sect[s];
                bu->img.sect[0].file_off += src - img.sect[s].vaddr;
                bu->img.sect[0].vaddr = c; bu->img.sect[0].size = size;
                nu++;
            }
        }
        /* A unit may jump into another (an overlay branching back into the
         * resident loop): those targets become functions of the unit that
         * holds them. Repeat until no unit gains an entry point. */
        /* Overlays that share a load address never call each other: a
         * target only seeds units at another address. */
        for (int k = 0; k < nu; k++) mpe_flow(&u[k].img, u[k].img.entry, &u[k].flow);
        for (int again = nu > 1; again; ) {
            again = 0;
            memset(grew, 0, sizeof grew);
            /* and a unit's own entry points in the part another unit (at
             * another address) overlays, where both hold the same code: the
             * library header Tempest 3000 links into a resident and into
             * each overlay that replaces its tail. */
            for (int j = 0; j < nu; j++)
                for (int x = 0; x < u[j].flow.next + u[j].flow.nfuncs; x++)
                    for (int k = 1; k < nu; k++) {   /* the program's own discovery is already complete */
                        uint32_t t = x < u[j].flow.next ? u[j].flow.ext[x] : u[j].flow.funcs[x - u[j].flow.next];
                        if (k == j || u[k].img.sect[0].vaddr == u[j].img.sect[0].vaddr || mpe_sect_of(&u[k].img, t) < 0) continue;
                        if (x >= u[j].flow.next) {
                            const coff_sect_t *sj = &u[j].img.sect[0], *sk = &u[k].img.sect[0];
                            uint32_t n = 16;
                            if (t - sj->vaddr + n > sj->size || t - sk->vaddr + n > sk->size ||
                                memcmp(img.coff + sj->file_off + (t - sj->vaddr), img.coff + sk->file_off + (t - sk->vaddr), n)) continue;
                        }
                        int known = 0;
                        for (int y = 0; y < nseeds[k]; y++) known |= seeds[k][y] == t;
                        if (known) continue;
                        seeds[k] = realloc(seeds[k], (nseeds[k] + 1) * 4); seeds[k][nseeds[k]++] = t; grew[k] = again = 1;
                    }
            for (int k = 1; k < nu; k++)
                if (grew[k]) {
                    mpe_flow_free(&u[k].flow);
                    mpe_flow_seeded(&u[k].img, u[k].img.entry, seeds[k], nseeds[k], &u[k].flow);
                }
        }
        for (int k = 0; k < nu; k++) free(seeds[k]);
        if (getenv("MPERECOMP_DEBUG"))
            for (int k = 0; k < nu; k++) {
                fprintf(stderr, "%s: %d functions, outside:", u[k].name, u[k].flow.nfuncs);
                for (int j = 0; j < u[k].flow.next; j++) fprintf(stderr, " %08x", u[k].flow.ext[j]);
                fprintf(stderr, "\n");
            }
        int r = mpe_emit(u, nu, argv[3], MPE_EMIT_FILES);
        for (int k = 0; k < nu; k++) mpe_flow_free(&u[k].flow);
        return r ? 1 : 0;
    }
    if (strcmp(argv[1], "dis") == 0) {
        uint32_t addr = argc >= 4 ? (uint32_t)strtoul(argv[3], NULL, 0) : img.entry;
        uint32_t want = argc >= 5 ? (uint32_t)strtoul(argv[4], NULL, 0) : 0x100;
        const coff_sect_t *sec = NULL;
        for (int i = 0; i < img.nsects; i++)
            if (img.sect[i].file_off && addr >= img.sect[i].vaddr && addr - img.sect[i].vaddr < img.sect[i].size) sec = &img.sect[i];
        if (!sec) { fprintf(stderr, "mperecomp: 0x%08x is not in a section with data\n", addr); return 1; }
        const uint8_t *base = img.coff + sec->file_off;
        uint32_t end = sec->vaddr + sec->size, stop = addr + want < end ? addr + want : end;
        int start_of_packet = 1, each = argc >= 6 && strcmp(argv[5], "--each") == 0;
        uint32_t pkt = addr;
        char text[128];
        if (each) {                 /* one packet from every halfword */
            for (uint32_t a = addr; a < stop; a += 2) {
                uint32_t at = a;
                do {
                    mpe_insn_t in;
                    if (mpe_decode(base + (at - sec->vaddr), end - at, at, a, &in)) {
                        if (at == a) printf("%08x\t.dc.w\n", a);   /* else: the SDK just ends the packet */
                        break;
                    }
                    mpe_format(&in, text, sizeof text);
                    if (getenv("MPE_DEBUG")) printf("; form %d end %d\n", (int)(in.form - mpe_forms), in.ends);
                    if (at == a) printf("%08x\t%s\n", a, text); else printf("\t%s\n", text);
                    at += in.len;
                    if (in.ends) break;
                } while (at < end && at - a < 32);
            }
            return 0;
        }
        while (addr < stop) {
            mpe_insn_t in;
            if (start_of_packet) pkt = addr;
            if (mpe_decode(base + (addr - sec->vaddr), end - addr, addr, pkt, &in)) {
                printf("%08x\t.dc.w $%02x%02x\n", addr, base[addr - sec->vaddr], base[addr - sec->vaddr + 1]);
                addr += 2; start_of_packet = 1;
                continue;
            }
            mpe_format(&in, text, sizeof text);
            if (getenv("MPE_DEBUG")) printf("; form %d end %d\n", (int)(in.form - mpe_forms), in.ends);
            if (start_of_packet) printf("%08x\t%s\n", addr, text); else printf("\t%s\n", text);
            addr += in.len;
            start_of_packet = in.ends;
        }
        return 0;
    }
    return usage();
}
